#include "MultipartContentIO.hpp"

#include <algorithm>
#include <stdexcept>
#include <limits>
#include <utility>

#include <libecap/common/errors.h>

#include "ContentIOFactory.hpp"
#include "Log.hpp"
#include "MetadataFilterFactory.hpp"

static const std::string CRLF("\r\n");
static const std::string TRAILER("--\r\n");

using namespace ExifAdapter;

//------------------------------------------------------------------------------
class MultipartContentIO::FormData {
public:
	FormData(
		std::string headers,
		libecap::shared_ptr<ContentIO> content,
		libecap::shared_ptr<MetadataFilter> filter)
		: headers(std::move(headers)),
		  headers_with_crlf(CRLF + this->headers),
		  content(std::move(content)),
		  filter(std::move(filter)) {}

	libecap::size_type GetLength()
	{
		return headers.length() + content->GetLength();
        }

	const std::string headers;
	const std::string headers_with_crlf;
	libecap::shared_ptr<ContentIO> content;
	libecap::shared_ptr<MetadataFilter> filter;
};

//------------------------------------------------------------------------------
MultipartContentIO::MultipartContentIO(
	const std::string& content_type,
	libecap::size_type content_length)
	: parse_state(LOOK_FOR_BOUNDARY), content_length(content_length), offset(0)
{
	const std::string boundary_key = "boundary=";
	std::size_t pos = content_type.find(boundary_key);
	if (pos == std::string::npos) {
		std::string msg = "boundary not found";
		Log(libecap::flXaction | libecap::ilNormal) << msg;
		throw libecap::TextException(msg);
	}
	pos += boundary_key.length();

	boundary = std::string("--") + content_type.substr(pos);
	boundary_with_crlf = CRLF + boundary;
}

//------------------------------------------------------------------------------
MultipartContentIO::~MultipartContentIO()
{
}

//------------------------------------------------------------------------------
libecap::size_type MultipartContentIO::Write(const libecap::Area& data)
{
	bool repeat = false;
	libecap::size_type processed = 0;

	do {
		repeat = false;         	

		switch (parse_state) {
			case LOOK_FOR_BOUNDARY:
				{
					const libecap::size_type boundary_pos =
						FindString(data.start + processed,
						data.size - processed,
						boundary);
					if (boundary_pos != std::numeric_limits<libecap::size_type>::max()) {
						processed += boundary_pos + boundary.size() + 2;
						parse_state = PARSE_HEADERS;
						repeat = true;
					}
					break;
			        }
			case PARSE_HEADERS:
				{
					const libecap::size_type crlfcrlf_pos =
						FindString(data.start + processed,
						data.size - processed,
						CRLF + CRLF);
					if (crlfcrlf_pos != std::numeric_limits<libecap::size_type>::max()) {
						ParseHeaders(data.start + processed,
						crlfcrlf_pos + CRLF.size() * 2);
						processed += crlfcrlf_pos + CRLF.size() * 2;
						parse_state = PROCESS_DATA;
						repeat = true;
					}
					break;
				}
			case PROCESS_DATA:
				{
					const libecap::size_type boundary_pos =
						FindString(data.start + processed,
						data.size - processed,
						boundary);
					if (boundary_pos != std::numeric_limits<libecap::size_type>::max()) {
						if (boundary_pos >= CRLF.size())
							AppendData(data.start + processed,
								boundary_pos - CRLF.size());
						processed += boundary_pos;
						parse_state = LOOK_FOR_BOUNDARY;
						repeat = true;
					} else {
						const libecap::size_type remaining = data.size - processed;
						const libecap::size_type keep = std::min(
							remaining,
							static_cast<libecap::size_type>(boundary.size() + CRLF.size() - 1));
						const libecap::size_type safe_size = remaining - keep;

						// Keep a possible split boundary and its preceding CRLF in the host buffer.
						if (safe_size != 0)
							AppendData(data.start + processed, safe_size);
						processed += safe_size;
					}
					break;
	        		}
		};
	} while (repeat);

	return processed;
}

//------------------------------------------------------------------------------
void MultipartContentIO::Shift(libecap::size_type bytes)
{
	offset += bytes;
}

//------------------------------------------------------------------------------
void MultipartContentIO::ResetOffset()
{
	offset = 0;

	for (const auto& form_data : fields)
		form_data->content->ResetOffset();
}

//------------------------------------------------------------------------------
libecap::Area MultipartContentIO::Read(
	libecap::size_type offset,
	libecap::size_type size)
{
	if (size == 0 ||
		offset > std::numeric_limits<libecap::size_type>::max() - this->offset)
		return libecap::Area();

	libecap::size_type real_offset = offset + this->offset;
	libecap::Area result;

	const auto read_string = [&real_offset, size, &result](
		const std::string& str) {
		if (real_offset >= str.size()) {
			real_offset -= str.size();
			return false;
		}

		const libecap::size_type real_size = std::min(
			size,
			static_cast<libecap::size_type>(str.size() - real_offset));

		result = libecap::Area::FromTempBuffer(
			str.data() + real_offset,
			real_size);

		return true;
	};

	if (read_string(boundary))
		return result;

	for (const auto& form_data : fields) {
		if (read_string(form_data->headers_with_crlf))
			return result;

		const libecap::size_type content_size =
			form_data->content->GetLength();

		if (real_offset < content_size)
			return form_data->content->Read(real_offset, size);

		real_offset -= content_size;

		if (read_string(boundary_with_crlf))
			return result;
	}

	if (read_string(TRAILER))
		return result;

	return libecap::Area();
}

//------------------------------------------------------------------------------
void MultipartContentIO::ApplyFilter(
	const libecap::shared_ptr<MetadataFilter>& filter)
{
	static_cast<void>(filter);

	for (const auto& form_data : fields) {
		if (!form_data->filter)	continue;

		try {
			form_data->content->ApplyFilter(form_data->filter);
		} catch (const MetadataFilter::Exception& e) {
			Log(libecap::flXaction | libecap::ilDebug)
				<< "failed to apply filter " << e.what();
		}
	}
}

//------------------------------------------------------------------------------
std::uint64_t MultipartContentIO::GetLength() const
{
	std::uint64_t length = 0;

	for (const auto& form_data : fields) {
		length += boundary.size() + CRLF.size();
		length += form_data->GetLength();
		length += CRLF.size();
	}

	length += boundary.size() + TRAILER.size();

	return length;
}

//------------------------------------------------------------------------------
libecap::size_type MultipartContentIO::FindString(
	const char* start,
	libecap::size_type size,
	const std::string& to_find) const
{
	if (to_find.empty() || size < to_find.size())
		return std::numeric_limits<libecap::size_type>::max();

	for (std::size_t i = 0; i <= size - to_find.size(); ++i) {
		std::size_t j = 0;

		while (j < to_find.size() && start[i + j] == to_find[j])
			++j;

		if (j == to_find.size())
			return static_cast<libecap::size_type>(i);
	}

	return std::numeric_limits<libecap::size_type>::max();
}

//------------------------------------------------------------------------------
void MultipartContentIO::ParseHeaders(
	const char* data,
	libecap::size_type size)
{
	std::string headers(data, size);
	const std::string content_type = GetContentTypeFromHeaders(headers);

	auto filter = MetadataFilterFactory::CreateFilter(content_type);
	const bool can_be_stored_in_memory =
		!filter || filter->SupportsInMemoryProcessing();

	if (!filter)
		Log(libecap::flXaction | libecap::ilDebug)
			<< "can't create filter for type " << content_type;

	fields.emplace_back(
		libecap::shared_ptr<FormData>(new FormData(
			std::move(headers),
			ContentIOFactory::CreateContentIO(
				content_type,
				content_length,
				can_be_stored_in_memory),
			std::move(filter))));
}

//------------------------------------------------------------------------------
void MultipartContentIO::AppendData(
	const char* data,
	libecap::size_type size)
{
	fields.back()->content->Write(libecap::Area(data, size));
}

//------------------------------------------------------------------------------
std::string MultipartContentIO::GetContentTypeFromHeaders(
	const std::string& headers)
{
	static const std::string content_type_header = "Content-Type: ";

	const std::size_t header_pos = headers.find(content_type_header);
	if (header_pos == std::string::npos)
		return {};

	const std::size_t value_pos = header_pos + content_type_header.size();
	const std::size_t eol_pos = headers.find("\r\n", value_pos);

	if (eol_pos == std::string::npos)
		return {};

	return headers.substr(value_pos, eol_pos - value_pos);
}

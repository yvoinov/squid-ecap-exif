#include "MultipartContentIO.hpp"

#include <algorithm>
#include <cctype>
#include <limits>
#include <utility>

#include <libecap/common/errors.h>

#include "ContentIOFactory.hpp"
#include "Log.hpp"
#include "MetadataFilterFactory.hpp"

static const std::string CRLF("\r\n");
static const std::string HEADER_END("\r\n\r\n");
static const std::string CLOSING("--");
static const std::string TRAILER("--\r\n");

using namespace ExifAdapter;

//------------------------------------------------------------------------------
class MultipartContentIO::FormData {
public:
	FormData() : parser_state(true), finished(false) {}

	FormData(std::string headers,
		libecap::shared_ptr<ContentIO> content,
		libecap::shared_ptr<MetadataFilter> filter)
		: headers(std::move(headers)), headers_with_crlf(CRLF + this->headers),
		  content(std::move(content)), filter(std::move(filter)),
		  parser_state(false), finished(false) {}

	libecap::size_type GetLength()
	{
		return headers.length() + content->GetLength();
	}

	const std::string headers;
	const std::string headers_with_crlf;
	libecap::shared_ptr<ContentIO> content;
	libecap::shared_ptr<MetadataFilter> filter;
	std::string pending;
	bool parser_state;
	bool finished;
};

//------------------------------------------------------------------------------
MultipartContentIO::MultipartContentIO(const std::string& content_type,
	libecap::size_type content_length, bool can_be_stored_in_memory)
	: parse_state(LOOK_FOR_BOUNDARY), content_length(content_length),
	  can_be_stored_in_memory(can_be_stored_in_memory), offset(0) {
	// The first entry stores parser state and is not a multipart field.
	fields.emplace_back(libecap::shared_ptr<FormData>(new FormData()));

	std::size_t pos = content_type.find(';');
	while (pos != std::string::npos) {
		const std::size_t parameter_begin = pos + 1;
		const std::size_t parameter_end = content_type.find(';', parameter_begin);
		const std::size_t end = parameter_end == std::string::npos ?
			content_type.size() : parameter_end;
		const std::size_t equal = content_type.find('=', parameter_begin);

		if (equal != std::string::npos && equal < end) {
			std::size_t name_begin = parameter_begin;
			while (name_begin < equal &&
				(content_type[name_begin] == ' ' || content_type[name_begin] == '\t'))
				++name_begin;

			std::size_t name_end = equal;
			while (name_end > name_begin &&
				(content_type[name_end - 1] == ' ' || content_type[name_end - 1] == '\t'))
				--name_end;

			static const std::string boundary_name = "boundary";
			if (name_end - name_begin == boundary_name.size()) {
				bool matches = true;
				for (std::size_t i = 0; i < boundary_name.size(); ++i)
					if (static_cast<char>(std::tolower(static_cast<unsigned char>(
						content_type[name_begin + i]))) != boundary_name[i]) {
						matches = false;
						break;
					}

				if (matches) {
					std::size_t value_begin = equal + 1;
					while (value_begin < end &&
						(content_type[value_begin] == ' ' || content_type[value_begin] == '\t'))
						++value_begin;

					std::size_t value_end = end;
					while (value_end > value_begin &&
						(content_type[value_end - 1] == ' ' || content_type[value_end - 1] == '\t'))
						--value_end;

					if (value_end > value_begin && content_type[value_begin] == '"' &&
						content_type[value_end - 1] == '"') {
						++value_begin;
						--value_end;
					}

					if (value_begin < value_end)
						boundary = std::string("--") +
							content_type.substr(value_begin, value_end - value_begin);
					break;
				}
			}
		}

		pos = parameter_end;
	}

	if (boundary.empty()) {
		std::string msg = "boundary not found";
		Log(libecap::flXaction | libecap::ilNormal) << msg;
		throw libecap::TextException(msg);
	}

	boundary_with_crlf = CRLF + boundary;
}

//------------------------------------------------------------------------------
MultipartContentIO::~MultipartContentIO() {}

//------------------------------------------------------------------------------
libecap::size_type MultipartContentIO::Write(const libecap::Area& data)
{
	FormData& parser = *fields.front();
	if (parser.finished) return data.size;

	if (data.size)
		parser.pending.append(data.start, data.size);

	for (;;) {
		switch (parse_state) {
			case LOOK_FOR_BOUNDARY:
				{
					const std::size_t pos = parser.pending.find(boundary);
					if (pos == std::string::npos) {
						std::size_t keep = std::min(
							parser.pending.size(), boundary.size() - 1);
						while (keep && parser.pending.compare(
							parser.pending.size() - keep, keep,
							boundary, 0, keep) != 0)
							--keep;
						parser.pending.erase(0, parser.pending.size() - keep);
						return data.size;
					}

					const std::size_t suffix = pos + boundary.size();
					if (parser.pending.size() - suffix < 2) {
						parser.pending.erase(0, pos);
						return data.size;
					}

					const std::string delimiter = parser.pending.substr(suffix, 2);
					if (delimiter == CLOSING) {
						if (parser.pending.size() - suffix - 2 < CRLF.size())
							return data.size;
						if (parser.pending.compare(suffix + 2, CRLF.size(), CRLF) == 0) {
							parser.pending.clear();
							parser.finished = true;
							return data.size;
						}
					}
					if (delimiter != CRLF) {
						parser.pending.erase(0, pos + 1);
						continue;
					}

					parser.pending.erase(0, suffix + 2);
					parse_state = PARSE_HEADERS;
					continue;
				}
			case PARSE_HEADERS:
				{
					const std::size_t pos = parser.pending.find(HEADER_END);
					if (pos == std::string::npos)
						return data.size;

					const std::size_t headers_size = pos + CRLF.size() * 2;
					ParseHeaders(parser.pending.data(), headers_size);
					parser.pending.erase(0, headers_size);
					parse_state = PROCESS_DATA;
					continue;
				}
			case PROCESS_DATA:
				{
					const std::size_t pos = parser.pending.find(boundary_with_crlf);
					if (pos == std::string::npos) {
						std::size_t keep = std::min(
							parser.pending.size(), boundary_with_crlf.size() - 1);
						while (keep && parser.pending.compare(
							parser.pending.size() - keep, keep,
							boundary_with_crlf, 0, keep) != 0)
							--keep;

						const std::size_t append_size = parser.pending.size() - keep;
						if (append_size)
							AppendData(parser.pending.data(), append_size);
						parser.pending.erase(0, append_size);
						return data.size;
					}

					const std::size_t suffix = pos + boundary_with_crlf.size();
					if (parser.pending.size() - suffix < 2) {
						if (pos)
							AppendData(parser.pending.data(), pos);
						parser.pending.erase(0, pos);
						return data.size;
					}

					const std::string delimiter = parser.pending.substr(suffix, 2);
					if (delimiter == CLOSING) {
						if (parser.pending.size() - suffix - 2 < CRLF.size()) {
							if (pos)
								AppendData(parser.pending.data(), pos);
							parser.pending.erase(0, pos);
							return data.size;
						}
						if (parser.pending.compare(suffix + 2, CRLF.size(), CRLF) != 0) {
							AppendData(parser.pending.data(), pos + 1);
							parser.pending.erase(0, pos + 1);
							continue;
						}
					} else if (delimiter != CRLF) {
						AppendData(parser.pending.data(), pos + 1);
						parser.pending.erase(0, pos + 1);
						continue;
					}

					if (pos)
						AppendData(parser.pending.data(), pos);
					parser.pending.erase(0, suffix + 2);
					if (delimiter == CLOSING) {
						parser.pending.clear();
						parser.finished = true;
						return data.size;
					}

					parse_state = PARSE_HEADERS;
					continue;
				}
		}
	}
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
		if (!form_data->parser_state)
			form_data->content->ResetOffset();
}

//------------------------------------------------------------------------------
libecap::Area MultipartContentIO::Read(libecap::size_type offset, libecap::size_type size)
{
	if (size == 0 || offset > std::numeric_limits<libecap::size_type>::max() - this->offset)
		return libecap::Area();

	libecap::size_type real_offset = offset + this->offset;
	libecap::Area result;

	const auto read_string = [&real_offset, size, &result](
		const std::string& str) {
		if (real_offset >= str.size()) {
			real_offset -= str.size();
			return false;
		}

		const libecap::size_type real_size = std::min(size,
			static_cast<libecap::size_type>(str.size() - real_offset));

		result = libecap::Area::FromTempBuffer(str.data() + real_offset, real_size);

		return true;
	};

	if (read_string(boundary)) return result;

	for (const auto& form_data : fields) {
		if (form_data->parser_state) continue;
		if (read_string(form_data->headers_with_crlf))
			return result;

		const libecap::size_type content_size =	form_data->content->GetLength();

		if (real_offset < content_size)
			return form_data->content->Read(real_offset, size);

		real_offset -= content_size;

		if (read_string(boundary_with_crlf)) return result;
	}

	if (read_string(TRAILER)) return result;

	return libecap::Area();
}

//------------------------------------------------------------------------------
void MultipartContentIO::ApplyFilter(const libecap::shared_ptr<MetadataFilter>& filter)
{
	static_cast<void>(filter);

	for (const auto& form_data : fields) {
		if (form_data->parser_state || !form_data->filter) continue;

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
		if (form_data->parser_state) continue;
		length += boundary.size() + CRLF.size();
		length += form_data->GetLength();
		length += CRLF.size();
	}

	length += boundary.size() + TRAILER.size();

	return length;
}

//------------------------------------------------------------------------------
bool MultipartContentIO::IsComplete() const
{
	return fields.front()->finished;
}

//------------------------------------------------------------------------------
void MultipartContentIO::ParseHeaders(const char* data, libecap::size_type size)
{
	std::string headers(data, size);
	const std::string content_type = GetContentTypeFromHeaders(headers);

	auto filter = MetadataFilterFactory::CreateFilter(content_type);
	const bool store_in_memory = can_be_stored_in_memory &&
		(!filter || filter->SupportsInMemoryProcessing());

	if (!filter)
		Log(libecap::flXaction | libecap::ilDebug)
			<< "can't create filter for type " << content_type;

	fields.emplace_back(
		libecap::shared_ptr<FormData>(new FormData(
			std::move(headers),
			ContentIOFactory::CreateContentIO(
				content_type,
				content_length,
				store_in_memory,
				0),
			std::move(filter))));
}

//------------------------------------------------------------------------------
void MultipartContentIO::AppendData(const char* data, libecap::size_type size)
{
	fields.back()->content->Write(libecap::Area(data, size));
}

//------------------------------------------------------------------------------
std::string MultipartContentIO::GetContentTypeFromHeaders(const std::string& headers)
{
	std::size_t line_begin = 0;

	while (line_begin < headers.size()) {
		const std::size_t line_end = headers.find(CRLF, line_begin);
		if (line_end == std::string::npos) break;

		const std::size_t colon = headers.find(':', line_begin);
		if (colon != std::string::npos && colon < line_end &&
			colon - line_begin == 12) {
			static const std::string content_type_name = "content-type";
			bool matches = true;
			for (std::size_t i = 0; i < content_type_name.size(); ++i)
				if (static_cast<char>(std::tolower(
					static_cast<unsigned char>(headers[line_begin + i]))) !=
					content_type_name[i]) {
					matches = false;
					break;
				}

			if (matches) {
				std::size_t value_begin = colon + 1;
				while (value_begin < line_end &&
					(headers[value_begin] == ' ' || headers[value_begin] == '\t'))
					++value_begin;

				std::size_t value_end = line_end;
				while (value_end > value_begin &&
					(headers[value_end - 1] == ' ' || headers[value_end - 1] == '\t'))
					--value_end;

				return headers.substr(value_begin, value_end - value_begin);
			}
		}

		line_begin = line_end + CRLF.size();
	}

	return {};
}

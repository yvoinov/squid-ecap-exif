#include "MultipartContentIO.hpp"

#include <algorithm>
#include <cctype>
#include <cstring>
#include <limits>
#include <utility>


#include "Constants.hpp"
#include "ContentIOFactory.hpp"
#include "Log.hpp"
#include "MetadataFilterFactory.hpp"

using namespace ExifAdapter;

//------------------------------------------------------------------------------
class MultipartContentIO::FormData {
public:
	FormData() : parser_state(true), finished(false) {}

	FormData(std::string headers,
		libecap::shared_ptr<ContentIO> content,
		libecap::shared_ptr<MetadataFilter> filter)
		: headers_with_crlf(std::move(headers)),
		  content(std::move(content)), filter(std::move(filter)),
		  parser_state(false), finished(false) {
		headers_with_crlf.insert(0, Constants::CRLF);
	}

	libecap::size_type GetLength()
	{
		return headers_with_crlf.length() - Constants::CRLF.size() + content->GetLength();
	}

	std::string headers_with_crlf;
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
		const std::size_t separator_pos = content_type.find('=', parameter_begin);

		if (separator_pos != std::string::npos && separator_pos < end) {
			std::size_t name_begin = parameter_begin;
			while (name_begin < separator_pos &&
				(content_type[name_begin] == ' ' || content_type[name_begin] == '\t'))
				++name_begin;

			std::size_t name_end = separator_pos;
			while (name_end > name_begin &&
				(content_type[name_end - 1] == ' ' || content_type[name_end - 1] == '\t'))
				--name_end;

			if (name_end - name_begin == Constants::boundary_parameter_name_size) {
				bool matches = true;
				for (std::size_t i = 0; i < Constants::boundary_parameter_name_size; ++i)
					if (static_cast<char>(std::tolower(static_cast<unsigned char>(
						content_type[name_begin + i]))) != Constants::BOUNDARY_PARAMETER_NAME[i]) {
						matches = false;
						break;
					}

				if (matches) {
					std::size_t value_begin = separator_pos + 1;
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
		Log(libecap::flXaction | libecap::ilNormal) << "boundary not found";
		return;
	}

	boundary_with_crlf = Constants::CRLF + boundary;
}

//------------------------------------------------------------------------------
MultipartContentIO::~MultipartContentIO() {}

//------------------------------------------------------------------------------
namespace {

std::size_t find_sequence(const char* data, std::size_t size,
	const std::string& sequence)
{
	if (sequence.empty() || sequence.size() > size)
		return std::string::npos;

	const char* current = data;
	const char* end = data + (size - sequence.size() + 1);
	while (current < end) {
		current = static_cast<const char*>(std::memchr(
			current, sequence[0], static_cast<std::size_t>(end - current)));
		if (!current) return std::string::npos;
		if (std::memcmp(current, sequence.data(), sequence.size()) == 0)
			return static_cast<std::size_t>(current - data);
		++current;
	}

	return std::string::npos;
}

std::size_t find_combined(const std::string& pending, const char* data,
	std::size_t size, const std::string& sequence)
{
	const std::size_t pos = pending.find(sequence);
	if (pos != std::string::npos) return pos;

	const std::size_t first_crossing = pending.size() >= sequence.size() ?
		pending.size() - sequence.size() + 1 : 0;
	for (std::size_t i = first_crossing; i < pending.size(); ++i) {
		const std::size_t pending_size = pending.size() - i;
		const std::size_t data_size = sequence.size() - pending_size;
		if (data_size <= size &&
			std::memcmp(pending.data() + i, sequence.data(), pending_size) == 0 &&
			std::memcmp(data, sequence.data() + pending_size, data_size) == 0)
			return i;
	}

	const std::size_t pos_in_data = find_sequence(data, size, sequence);
	return pos_in_data == std::string::npos ? pos_in_data :
		pending.size() + pos_in_data;
}

bool combined_equals(const std::string& pending, const char* data,
	std::size_t size, std::size_t pos, const std::string& sequence,
	std::size_t sequence_size)
{
	if (pos > pending.size() + size ||
		sequence_size > pending.size() + size - pos)
		return false;

	const std::size_t pending_size = pos < pending.size() ?
		std::min(sequence_size, pending.size() - pos) : 0;
	if (pending_size && std::memcmp(
		pending.data() + pos, sequence.data(), pending_size) != 0)
		return false;

	const std::size_t data_size = sequence_size - pending_size;
	if (!data_size) return true;

	const std::size_t data_pos = pos + pending_size - pending.size();
	return data_pos <= size && data_size <= size - data_pos &&
		std::memcmp(data + data_pos, sequence.data() + pending_size,
			data_size) == 0;
}

enum DelimiterStatus {
	DELIMITER_NOT_FOUND,
	DELIMITER_INCOMPLETE,
	DELIMITER_INVALID,
	DELIMITER_PART,
	DELIMITER_CLOSE
};

DelimiterStatus find_delimiter(const std::string& pending, const char* data,
	std::size_t size, const std::string& sequence, std::size_t& pos)
{
	pos = find_combined(pending, data, size, sequence);
	if (pos == std::string::npos) return DELIMITER_NOT_FOUND;

	const std::size_t suffix = pos + sequence.size();
	const std::size_t available = pending.size() + size - suffix;
	if (available < 2) return DELIMITER_INCOMPLETE;

	if (combined_equals(pending, data, size, suffix,
		Constants::CLOSING, Constants::CLOSING.size())) {
		if (available < 4) return DELIMITER_INCOMPLETE;
		return combined_equals(pending, data, size, suffix + 2, Constants::CRLF, Constants::CRLF.size()) ?
			DELIMITER_CLOSE : DELIMITER_INVALID;
	}

	return combined_equals(pending, data, size, suffix, Constants::CRLF, Constants::CRLF.size()) ?
		DELIMITER_PART : DELIMITER_INVALID;
}

}

// Stage only an incomplete delimiter suffix or an unfinished part header.
libecap::size_type MultipartContentIO::Write(const libecap::Area& data)
{
	FormData& parser = *fields.front();
	if (parser.finished) return data.size;

	const char* input = data.start;
	std::size_t input_size = data.size;

	const auto consume = [&parser, &input, &input_size](std::size_t bytes) {
		if (bytes < parser.pending.size()) {
			parser.pending.erase(0, bytes);
			return;
		}

		bytes -= parser.pending.size();
		parser.pending.clear();
		if (bytes) input += bytes;
		input_size -= bytes;
	};

	const auto append = [this, &parser, &input](std::size_t pos, std::size_t size) {
		if (!size) return true;

		if (pos < parser.pending.size()) {
			const std::size_t pending_size = std::min(
				size, parser.pending.size() - pos);
			if (!AppendData(parser.pending.data() + pos, pending_size)) return false;
			pos += pending_size;
			size -= pending_size;
		}

		return !size || AppendData(input + (pos - parser.pending.size()), size);
	};

	const auto retain = [&parser, &input](std::size_t pos, std::size_t size) {
		if (!size) {
			parser.pending.clear();
			return;
		}

		if (pos < parser.pending.size()) {
			const std::size_t pending_size = std::min(
				size, parser.pending.size() - pos);
			parser.pending.erase(0, pos);
			parser.pending.resize(pending_size);
			if (size > pending_size)
				parser.pending.append(input, size - pending_size);
		} else {
			parser.pending.assign(input + (pos - parser.pending.size()), size);
		}
	};

	for (;;) {
		switch (parse_state) {
			case LOOK_FOR_BOUNDARY:
				{
					std::size_t pos;
					const DelimiterStatus status = find_delimiter(
						parser.pending, input, input_size, boundary, pos);
					const std::size_t total = parser.pending.size() + input_size;
					if (status == DELIMITER_NOT_FOUND) {
						std::size_t keep = std::min(total, boundary.size() - 1);
						while (keep && !combined_equals(parser.pending, input,
							input_size, total - keep, boundary, keep))
							--keep;
						retain(total - keep, keep);
						return data.size;
					}
					if (status == DELIMITER_INCOMPLETE) {
						retain(pos, total - pos);
						return data.size;
					}
					if (status == DELIMITER_INVALID) {
						consume(pos + 1);
						continue;
					}
					if (status == DELIMITER_CLOSE) {
						parser.pending.clear();
						parser.finished = true;
						return data.size;
					}

					consume(pos + boundary.size() + 2);
					parse_state = PARSE_HEADERS;
					continue;
				}

			case PARSE_HEADERS:
				{
					const std::size_t pos = find_combined(
						parser.pending, input, input_size, Constants::HEADER_END);
					if (pos == std::string::npos) {
						if (input_size) parser.pending.append(input, input_size);
						return data.size;
					}

					const std::size_t headers_size = pos + Constants::HEADER_END.size();
					if (parser.pending.empty()) {
						if (!ParseHeaders(input, headers_size)) return 0;
					} else if (headers_size <= parser.pending.size()) {
						if (!ParseHeaders(parser.pending.data(), headers_size)) return 0;
					} else {
						const std::size_t extra = headers_size - parser.pending.size();
						parser.pending.append(input, extra);
						input += extra;
						input_size -= extra;
						if (!ParseHeaders(parser.pending.data(), headers_size)) return 0;
					}
					consume(headers_size);
					parse_state = PROCESS_DATA;
					continue;
				}
			case PROCESS_DATA:
				{
					std::size_t pos;
					const DelimiterStatus status = find_delimiter(
						parser.pending, input, input_size, boundary_with_crlf, pos);
					const std::size_t total = parser.pending.size() + input_size;
					if (status == DELIMITER_NOT_FOUND) {
						std::size_t keep = std::min(
							total, boundary_with_crlf.size() - 1);
						while (keep && !combined_equals(parser.pending, input,
							input_size, total - keep, boundary_with_crlf, keep))
							--keep;
						if (!append(0, total - keep)) return 0;
						retain(total - keep, keep);
						return data.size;
					}
					if (status == DELIMITER_INCOMPLETE) {
						if (!append(0, pos)) return 0;
						retain(pos, total - pos);
						return data.size;
					}
					if (status == DELIMITER_INVALID) {
						if (!append(0, pos + 1)) return 0;
						consume(pos + 1);
						continue;
					}

					if (!append(0, pos)) return 0;
					if (status == DELIMITER_CLOSE) {
						parser.pending.clear();
						parser.finished = true;
						return data.size;
					}

					consume(pos + boundary_with_crlf.size() + 2);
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

	if (read_string(Constants::TRAILER)) return result;

	return libecap::Area();
}

//------------------------------------------------------------------------------
ContentIO::FilterResult MultipartContentIO::ApplyFilter(
	const libecap::shared_ptr<MetadataFilter>& filter, std::string& error)
{
	static_cast<void>(filter);

	for (const auto& form_data : fields) {
		if (form_data->parser_state || !form_data->filter) continue;

		std::string part_error;
		const FilterResult result =
			form_data->content->ApplyFilter(form_data->filter, part_error);
		if (result == FilterResult::Failed) {
			error = part_error;
			return FilterResult::Failed;
		}
		if (result == FilterResult::FilterFailed)
			Log(libecap::flXaction | libecap::ilDebug)
				<< "failed to apply multipart part filter: " << part_error;
	}

	return FilterResult::Success;
}

//------------------------------------------------------------------------------
std::uint64_t MultipartContentIO::GetLength() const
{
	std::uint64_t length = 0;

	for (const auto& form_data : fields) {
		if (form_data->parser_state) continue;
		length += boundary.size() + Constants::CRLF.size();
		length += form_data->GetLength();
		length += Constants::CRLF.size();
	}

	length += boundary.size() + Constants::TRAILER.size();

	return length;
}

//------------------------------------------------------------------------------
bool MultipartContentIO::HasError(std::string& error) const
{
	for (const auto& form_data : fields)
		if (!form_data->parser_state && form_data->content->HasError(error))
			return true;
	return false;
}

//------------------------------------------------------------------------------
bool MultipartContentIO::IsComplete() const
{
	return !boundary.empty() && fields.front()->finished;
}

//------------------------------------------------------------------------------
bool MultipartContentIO::ParseHeaders(const char* data, libecap::size_type size)
{
	std::string headers(data, size);
	const std::string content_type = GetContentTypeFromHeaders(headers);

	auto filter = MetadataFilterFactory::CreateFilter(content_type);
	const bool store_in_memory = can_be_stored_in_memory &&
		(!filter || filter->SupportsInMemoryProcessing());

	if (!filter)
		Log(libecap::flXaction | libecap::ilDebug)
			<< "can't create filter for type " << content_type;

	libecap::shared_ptr<ContentIO> content = ContentIOFactory::CreateContentIO(
		content_type, content_length, store_in_memory, 0);
	if (!content) {
		Log(libecap::flXaction | libecap::ilNormal)
			<< "failed to create multipart part storage";
		return false;
	}

	fields.emplace_back(libecap::shared_ptr<FormData>(new FormData(
		std::move(headers), std::move(content), std::move(filter))));
	return true;
}

//------------------------------------------------------------------------------
bool MultipartContentIO::AppendData(const char* data, libecap::size_type size)
{
	return fields.back()->content->Write(libecap::Area(data, size)) == size;
}

//------------------------------------------------------------------------------
std::string MultipartContentIO::GetContentTypeFromHeaders(const std::string& headers)
{
	std::size_t line_begin = 0;

	while (line_begin < headers.size()) {
		const std::size_t line_end = headers.find(Constants::CRLF, line_begin);
		if (line_end == std::string::npos) break;

		const std::size_t colon = headers.find(':', line_begin);
		if (colon != std::string::npos && colon < line_end &&
			colon - line_begin == Constants::content_type_header_name_size) {
			bool matches = true;
			for (std::size_t i = 0; i < Constants::content_type_header_name_size; ++i)
				if (static_cast<char>(std::tolower(
					static_cast<unsigned char>(headers[line_begin + i]))) !=
					Constants::CONTENT_TYPE_HEADER_NAME[i]) {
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

		line_begin = line_end + Constants::CRLF.size();
	}

	return {};
}

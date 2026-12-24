#ifndef EXIF_ADAPTER_MULTIPART_CONTENT_IO_HPP
#define EXIF_ADAPTER_MULTIPART_CONTENT_IO_HPP

#include <list>

#include "ContentIO.hpp"

namespace ExifAdapter {

class MultipartContentIO : public ContentIO {
public:
	MultipartContentIO(const std::string& content_type,
		libecap::size_type content_length, bool can_be_stored_in_memory);
	~MultipartContentIO();

	libecap::size_type Write(const libecap::Area& data);
	void Shift(libecap::size_type bytes);
	void ResetOffset();
	libecap::Area Read(libecap::size_type offset, libecap::size_type size);
	FilterResult ApplyFilter(const libecap::shared_ptr<MetadataFilter>& filter,
		std::string& error);
	std::uint64_t GetLength() const;
	bool HasError(std::string& error) const override;
	bool IsComplete() const;
	bool IsValid() const { return !boundary.empty(); }

private:
	enum ParseState {
		LOOK_FOR_BOUNDARY,
		PARSE_HEADERS,
		PROCESS_DATA,
	};

	class FormData;

	bool ParseHeaders(const char* start, libecap::size_type size);
	bool AppendData(const char* start, libecap::size_type size);
	std::string GetContentTypeFromHeaders(const std::string& headers);

	ParseState parse_state;
	std::string boundary;
	std::string boundary_with_crlf;
	libecap::size_type content_length;
	bool can_be_stored_in_memory;

	std::list<libecap::shared_ptr<FormData>> fields;

	libecap::size_type offset;
};

}

#endif

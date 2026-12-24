#ifndef EXIF_ADAPTER_CONTENT_MEMORY_IO_HPP
#define EXIF_ADAPTER_CONTENT_MEMORY_IO_HPP

#include "ContentIO.hpp"

namespace ExifAdapter {

class MemoryAreaDetails;

class ContentMemoryIO : public ContentIO {
public:
	ContentMemoryIO(libecap::size_type expected_size);
	~ContentMemoryIO();

	libecap::size_type Write(const libecap::Area& data);
	void Shift(libecap::size_type bytes);
	void ResetOffset();
	libecap::Area Read(libecap::size_type offset, libecap::size_type size);
	FilterResult ApplyFilter(const libecap::shared_ptr<MetadataFilter>& filter,
		std::string& error);
	std::uint64_t GetLength() const;

private:
	libecap::shared_ptr<MemoryAreaDetails> area_details;
	libecap::size_type size;
	libecap::size_type offset;
	libecap::size_type written;
};

}

#endif

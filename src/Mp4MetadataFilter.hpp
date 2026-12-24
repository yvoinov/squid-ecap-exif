#ifndef EXIF_ADAPTER_MP4_METADATA_FILTER_HPP
#define EXIF_ADAPTER_MP4_METADATA_FILTER_HPP

#include "MetadataFilter.hpp"

namespace ExifAdapter {

class Mp4MetadataFilter : public MetadataFilter {
public:
	Mp4MetadataFilter();
	~Mp4MetadataFilter();

	bool ProcessFile(const std::string& path, std::string& error);
	bool ProcessMemory(std::uint8_t** buffer, libecap::size_type* size, std::string& error);

	bool CanProcess(const std::string& path) const;
	bool CanProcess(std::uint8_t* buffer, libecap::size_type size) const;

	bool SupportsInMemoryProcessing() const;
};

}

#endif

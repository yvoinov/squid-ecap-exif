#ifndef EXIF_ADAPTER_EXIV_METADATA_FILTER_HPP
#define EXIF_ADAPTER_EXIV_METADATA_FILTER_HPP

#include "MetadataFilter.hpp"

namespace ExifAdapter {

class ExivMetadataFilter : public MetadataFilter {
public:
	ExivMetadataFilter();
	~ExivMetadataFilter();

	bool ProcessFile(const std::string& path, std::string& error);

	bool ProcessMemory(std::uint8_t** buffer, libecap::size_type* size, std::string& error);

	bool CanProcess(const std::string& path) const;
	bool CanProcess(std::uint8_t* buffer, libecap::size_type size) const;

	bool SupportsInMemoryProcessing() const;

private:
	bool IsImageTypeSupported(int type) const;
};

}

#endif

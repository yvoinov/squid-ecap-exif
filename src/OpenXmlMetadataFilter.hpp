#ifndef EXIF_ADAPTER_OPEN_XML_METADATA_FILTER_HPP
#define EXIF_ADAPTER_OPEN_XML_METADATA_FILTER_HPP

#include "MetadataFilter.hpp"

struct zip;

namespace ExifAdapter {

class OpenXmlMetadataFilter : public MetadataFilter {
public:
	OpenXmlMetadataFilter();
	~OpenXmlMetadataFilter();

	bool ProcessFile(const std::string& path, std::string& error);

	bool ProcessMemory(std::uint8_t** buffer, libecap::size_type* size, std::string& error);

	bool CanProcess(const std::string& path) const;
	bool CanProcess(std::uint8_t* buffer, libecap::size_type size) const;

	bool SupportsInMemoryProcessing() const;

private:
	bool CanProcess(struct zip* archive) const;
};

}

#endif

#ifndef EXIF_ADAPTER_RUNTIME_METADATA_FILTER_HPP
#define EXIF_ADAPTER_RUNTIME_METADATA_FILTER_HPP

#include <list>

#include <libecap/common/memory.h>

#include "MetadataFilter.hpp"

namespace ExifAdapter {

class RuntimeMetadataFilter : public MetadataFilter {
public:
	RuntimeMetadataFilter();
	~RuntimeMetadataFilter();

	bool ProcessFile(const std::string& path, std::string& error);

	bool ProcessMemory(std::uint8_t** buffer, libecap::size_type* size, std::string& error);

	bool IsMimeTypeSupported(const std::string& mime_type) const;

	bool CanProcess(const std::string& path) const;
	bool CanProcess(std::uint8_t* buffer, libecap::size_type size) const;

	bool SupportsInMemoryProcessing() const;
};

}

#endif

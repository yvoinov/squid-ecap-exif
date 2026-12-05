#ifndef __MP4_METADATA_FILTER_HPP__
#define __MP4_METADATA_FILTER_HPP__

#include "MetadataFilter.hpp"

namespace ExifAdapter {

class Mp4MetadataFilter : public MetadataFilter {
public:
	Mp4MetadataFilter();
	~Mp4MetadataFilter();

	void ProcessFile(const std::string& path);

	void ProcessMemory(std::uint8_t** buffer, libecap::size_type* size);

	bool CanProcess(const std::string& path) const;
	bool CanProcess(std::uint8_t* buffer, libecap::size_type size) const;

	bool SupportsInMemoryProcessing() const;

private:
	bool IsFtypSupported(const char* atom) const;
	void ProcessMoov(std::uint8_t* buffer, std::uint64_t size);
};

}

#endif

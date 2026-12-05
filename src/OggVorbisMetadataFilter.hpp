#ifndef __OGG_VORBIS_METADATA_FILTER_HPP__
#define __OGG_VORBIS_METADATA_FILTER_HPP__

#include "MetadataFilter.hpp"

namespace ExifAdapter {

class OggVorbisMetadataFilter : public MetadataFilter {
public:
	OggVorbisMetadataFilter();
	~OggVorbisMetadataFilter();

	void ProcessFile(const std::string& path);

	void ProcessMemory(std::uint8_t** buffer, libecap::size_type* size);

	bool CanProcess(const std::string& path) const;
	bool CanProcess(std::uint8_t* buffer, libecap::size_type size) const;

	bool SupportsInMemoryProcessing() const;
};

}

#endif

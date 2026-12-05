#ifndef __EXIV_METADATA_FILTER_HPP__
#define __EXIV_METADATA_FILTER_HPP__

#include "MetadataFilter.hpp"

namespace ExifAdapter {

class ExivMetadataFilter : public MetadataFilter {
public:
	ExivMetadataFilter();
	~ExivMetadataFilter();

	void ProcessFile(const std::string& path);

	void ProcessMemory(
		std::uint8_t** buffer,
		libecap::size_type* size);

	bool CanProcess(const std::string& path) const;
	bool CanProcess(
		std::uint8_t* buffer,
		libecap::size_type size) const;

	bool SupportsInMemoryProcessing() const;

private:
	bool IsImageTypeSupported(int type) const;
};

}

#endif

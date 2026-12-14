#ifndef EXIF_ADAPTER_PDF_METADATA_FILTER_HPP
#define EXIF_ADAPTER_PDF_METADATA_FILTER_HPP

#include "MetadataFilter.hpp"

namespace ExifAdapter {

class PdfMetadataFilter : public MetadataFilter {
public:
	PdfMetadataFilter();
	~PdfMetadataFilter();

	void ProcessFile(const std::string& path);

	void ProcessMemory(std::uint8_t** buffer, libecap::size_type* size);

	bool CanProcess(const std::string& path) const;
	bool CanProcess(std::uint8_t* buffer, libecap::size_type size) const;

	bool SupportsInMemoryProcessing() const;
};

}

#endif

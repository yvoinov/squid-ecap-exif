#ifndef EXIF_ADAPTER_METADATA_FILTER_FACTORY_HPP
#define EXIF_ADAPTER_METADATA_FILTER_FACTORY_HPP

#include <list>

#include <libecap/common/memory.h>

#include "MetadataFilter.hpp"

namespace ExifAdapter {

class MetadataFilterFactory {
public:
	static libecap::shared_ptr<MetadataFilter> CreateFilter(const std::string& mime_type);
	static bool IsMimeTypeSupported(const std::string& mime_type);

	using MetadataFilterList = std::list<libecap::shared_ptr<MetadataFilter>>;
	static const MetadataFilterList& GetFilters();
};

}

#endif

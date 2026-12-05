#include "MetadataFilter.hpp"

#include <algorithm>

using namespace ExifAdapter;

//------------------------------------------------------------------------------
bool MetadataFilter::IsMimeTypeSupported(const std::string& mime_type) const
{
	if (std::find(mime_types.begin(), mime_types.end(), mime_type) == mime_types.end())
		return false;

	return true;
}

//------------------------------------------------------------------------------
std::size_t MetadataFilter::DisableMimeTypes(const std::vector<std::string>& mime_types_to_exclude)
{
	for (const auto& type : mime_types_to_exclude) {
		mime_types.erase(
			std::remove(mime_types.begin(), mime_types.end(), type),
			mime_types.end());
	}

	return mime_types.size();
}

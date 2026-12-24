#include "RuntimeMetadataFilter.hpp"

#include "Log.hpp"
#include "MetadataFilterFactory.hpp"

using namespace ExifAdapter;

//------------------------------------------------------------------------------
RuntimeMetadataFilter::RuntimeMetadataFilter() {}

//------------------------------------------------------------------------------
RuntimeMetadataFilter::~RuntimeMetadataFilter() {}

//------------------------------------------------------------------------------
bool RuntimeMetadataFilter::ProcessFile(const std::string& path, std::string& error)
{
	const auto& filters = MetadataFilterFactory::GetFilters();

	for (const auto& filter : filters) {
		if (!filter->CanProcessFileThreadSafe(path))
			continue;

		return filter->ProcessFileThreadSafe(path, error);
	}

	Log(libecap::flXaction | libecap::ilDebug)
		<< "no filter found";
	return true;
}

//------------------------------------------------------------------------------
bool RuntimeMetadataFilter::ProcessMemory(std::uint8_t** buffer, libecap::size_type* size, std::string& error)
{
	const auto& filters = MetadataFilterFactory::GetFilters();

	for (const auto& filter : filters) {
		if (!filter->CanProcessMemoryThreadSafe(*buffer, *size))
			continue;

		return filter->ProcessMemoryThreadSafe(buffer, size, error);
	}

	Log(libecap::flXaction | libecap::ilDebug)
		<< "no filter found";
	return true;
}

//------------------------------------------------------------------------------
bool RuntimeMetadataFilter::IsMimeTypeSupported(const std::string& mime_type) const
{
	const auto& filters = MetadataFilterFactory::GetFilters();

	for (const auto& filter : filters)
		if (filter->IsMimeTypeSupported(mime_type))
			return true;

	return false;
}

//------------------------------------------------------------------------------
bool RuntimeMetadataFilter::CanProcess(const std::string& path) const
{
	const auto& filters = MetadataFilterFactory::GetFilters();

	for (const auto& filter : filters)
		if (filter->CanProcessFileThreadSafe(path))
			return true;

	return false;
}

//------------------------------------------------------------------------------
bool RuntimeMetadataFilter::CanProcess(std::uint8_t* buffer, libecap::size_type size) const
{
	const auto& filters = MetadataFilterFactory::GetFilters();

	for (const auto& filter : filters)
		if (filter->CanProcessMemoryThreadSafe(buffer, size))
			return true;

	return false;
}

//------------------------------------------------------------------------------
bool RuntimeMetadataFilter::SupportsInMemoryProcessing() const
{
	// not all filters can support in-memory processing
	return false;
}

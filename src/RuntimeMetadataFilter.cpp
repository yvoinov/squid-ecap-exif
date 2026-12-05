#include "RuntimeMetadataFilter.hpp"

#include "Log.hpp"
#include "MetadataFilterFactory.hpp"

using namespace ExifAdapter;

//------------------------------------------------------------------------------
RuntimeMetadataFilter::RuntimeMetadataFilter()
{
}

//------------------------------------------------------------------------------
RuntimeMetadataFilter::~RuntimeMetadataFilter()
{
}

//------------------------------------------------------------------------------
void RuntimeMetadataFilter::ProcessFile(const std::string& path)
{
	const auto& filters = MetadataFilterFactory::GetFilters();

	for (const auto& filter : filters) {
		if (!filter->CanProcess(path))
			continue;

		filter->ProcessFile(path);
		return;
	}

	Log(libecap::flXaction | libecap::ilDebug)
		<< "no filter found";
}

//------------------------------------------------------------------------------
void RuntimeMetadataFilter::ProcessMemory(std::uint8_t** buffer, libecap::size_type* size)
{
	const auto& filters = MetadataFilterFactory::GetFilters();

	for (const auto& filter : filters) {
		if (!filter->CanProcess(*buffer, *size))
			continue;

		filter->ProcessMemory(buffer, size);
		return;
	}

	Log(libecap::flXaction | libecap::ilDebug)
		<< "no filter found";
}
//------------------------------------------------------------------------------
bool RuntimeMetadataFilter::IsMimeTypeSupported(
	const std::string& mime_type) const
{
	const auto& filters = MetadataFilterFactory::GetFilters();

	for (const auto& filter : filters) {
		if (filter->IsMimeTypeSupported(mime_type))
			return true;
	}

	return false;
}

//------------------------------------------------------------------------------
bool RuntimeMetadataFilter::CanProcess(const std::string& path) const
{
	const auto& filters = MetadataFilterFactory::GetFilters();

	for (const auto& filter : filters) {
		if (filter->CanProcess(path))
			return true;
	}

	return false;
}

//------------------------------------------------------------------------------
bool RuntimeMetadataFilter::CanProcess(
	std::uint8_t* buffer,
	libecap::size_type size) const
{
	const auto& filters = MetadataFilterFactory::GetFilters();

	for (const auto& filter : filters) {
		if (filter->CanProcess(buffer, size))
			return true;
	}

	return false;
}

//------------------------------------------------------------------------------
bool RuntimeMetadataFilter::SupportsInMemoryProcessing() const
{
	// not all filters can support in-memory processing
	return false;
}

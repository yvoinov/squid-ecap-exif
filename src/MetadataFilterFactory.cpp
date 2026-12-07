#include "MetadataFilterFactory.hpp"

#include <algorithm>
#include <cstring>

#include "Config.hpp"
#include "ExivMetadataFilter.hpp"
#include "Log.hpp"
#include "Mp3MetadataFilter.hpp"
#include "Mp4MetadataFilter.hpp"
#include "OdfMetadataFilter.hpp"
#include "OggVorbisMetadataFilter.hpp"
#include "OpenXmlMetadataFilter.hpp"
#include "PdfMetadataFilter.hpp"
#include "RuntimeMetadataFilter.hpp"

class FilterRegistry {
public:
	void RegisterFilter(libecap::shared_ptr<ExifAdapter::MetadataFilter> filter)
	{
		filters.emplace_back(filter);
	}

	const ExifAdapter::MetadataFilterFactory::MetadataFilterList& GetFilters()
	{
		return filters;
	}

private:
	ExifAdapter::MetadataFilterFactory::MetadataFilterList filters;
};

static FilterRegistry& GetFilterRegistry()
{
	static FilterRegistry registry;

	static const bool initialized = []() {
		const auto& excluded_types =
			ExifAdapter::Config::GetConfig()->GetExcludedTypes();

		const auto register_filter = [&excluded_types](
			libecap::shared_ptr<ExifAdapter::MetadataFilter> filter,
			const char* name) {
			if (filter->DisableMimeTypes(excluded_types) != 0) {
				ExifAdapter::Log(libecap::flXaction | libecap::ilDebug)
					<< "registered " << name;
				registry.RegisterFilter(filter);
			}
		};

		register_filter(
			libecap::shared_ptr<ExifAdapter::MetadataFilter>(
				new ExifAdapter::ExivMetadataFilter()),
			"ExifAdapter::ExivMetadataFilter");

		register_filter(
			libecap::shared_ptr<ExifAdapter::MetadataFilter>(
				new ExifAdapter::Mp4MetadataFilter()),
			"ExifAdapter::Mp4MetadataFilter");

		register_filter(
			libecap::shared_ptr<ExifAdapter::MetadataFilter>(
				new ExifAdapter::Mp3MetadataFilter()),
			"ExifAdapter::Mp3MetadataFilter");

		register_filter(
			libecap::shared_ptr<ExifAdapter::MetadataFilter>(
				new ExifAdapter::OggVorbisMetadataFilter()),
			"ExifAdapter::OggVorbisMetadataFilter");

		register_filter(
			libecap::shared_ptr<ExifAdapter::MetadataFilter>(
				new ExifAdapter::PdfMetadataFilter()),
			"ExifAdapter::PdfMetadataFilter");

		register_filter(
			libecap::shared_ptr<ExifAdapter::MetadataFilter>(
				new ExifAdapter::OdfMetadataFilter()),
			"ExifAdapter::OdfMetadataFilter");

		register_filter(
			libecap::shared_ptr<ExifAdapter::MetadataFilter>(
				new ExifAdapter::OpenXmlMetadataFilter()),
			"ExifAdapter::OpenXmlMetadataFilter");

		return true;
	}();

	static_cast<void>(initialized);
	return registry;
}

static bool IsMimeTypeExcluded(const std::string& type)
{
	const std::vector<std::string>& excluded_types = ExifAdapter::Config::GetConfig()->GetExcludedTypes();
	if (std::find(excluded_types.begin(), excluded_types.end(), type) == excluded_types.end())
		return false;

	return true;
}

using namespace ExifAdapter;

//------------------------------------------------------------------------------
libecap::shared_ptr<MetadataFilter> MetadataFilterFactory::CreateFilter(const std::string& mime_type)
{
	static const char octet_stream[] = "application/octet-stream";
	static const char multipart_form_data[] = "multipart/form-data";

	if (mime_type.empty() ||
		mime_type.compare(0, sizeof(multipart_form_data) - 1,
			multipart_form_data) == 0)
		return libecap::shared_ptr<MetadataFilter>();

	if (mime_type.compare(0, sizeof(octet_stream) - 1, octet_stream) == 0) {
		if (IsMimeTypeExcluded(octet_stream))
			return libecap::shared_ptr<MetadataFilter>();

		Log(libecap::flXaction | libecap::ilDebug)
			<< "creating runtime metadata filter for "
			<< octet_stream << " mime type";

		return libecap::shared_ptr<MetadataFilter>(
			new RuntimeMetadataFilter());
	}

	const auto& filters = GetFilterRegistry().GetFilters();

	for (const auto& filter : filters) {
		if (filter->IsMimeTypeSupported(mime_type))
			return filter;
	}

	if (IsMimeTypeExcluded(mime_type))
		return libecap::shared_ptr<MetadataFilter>();

	Log(libecap::flXaction | libecap::ilDebug)
		<< "creating runtime metadata filter for unregistered mime type "
		<< mime_type;

	return libecap::shared_ptr<MetadataFilter>(
		new RuntimeMetadataFilter());
}

//------------------------------------------------------------------------------
bool MetadataFilterFactory::IsMimeTypeSupported(const std::string& mime_type)
{
	static constexpr const char* multipart_form_data =
		"multipart/form-data";
	static constexpr const char* octet_stream =
		"application/octet-stream";

	if (mime_type.compare(0, std::strlen(multipart_form_data),
			multipart_form_data) == 0)
		return !IsMimeTypeExcluded(multipart_form_data);

	if (mime_type.compare(0, std::strlen(octet_stream),
			octet_stream) == 0)
		return !IsMimeTypeExcluded(octet_stream);

	const auto& filters = GetFilterRegistry().GetFilters();

	for (const auto& filter : filters) {
		if (filter->IsMimeTypeSupported(mime_type))
			return true;
	}

	return !IsMimeTypeExcluded(mime_type);
}

//------------------------------------------------------------------------------
const MetadataFilterFactory::MetadataFilterList& MetadataFilterFactory::GetFilters()
{
	return GetFilterRegistry().GetFilters();
}

#include "MetadataFilterFactory.hpp"

#include <algorithm>
#include <cctype>
#include <utility>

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

static std::string get_media_type(const std::string& value)
{
	const std::size_t end = value.find(';');
	std::string media_type = value.substr(0, end);
	const std::size_t begin = media_type.find_first_not_of(" \t");
	if (begin == std::string::npos) return {};

	media_type.erase(0, begin);
	const std::size_t last = media_type.find_last_not_of(" \t");
	media_type.erase(last + 1);
	std::transform(media_type.begin(), media_type.end(), media_type.begin(),
		[](unsigned char c) { return static_cast<char>(std::tolower(c)); });
	return media_type;
}

class FilterRegistry {
public:
	void RegisterFilter(libecap::shared_ptr<ExifAdapter::MetadataFilter> filter)
	{
		filters.emplace_back(std::move(filter));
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
		const auto& configured_excluded_types =
			ExifAdapter::Config::GetConfig()->GetExcludedTypes();
		std::vector<std::string> excluded_types;
		for (const auto& type : configured_excluded_types)
			excluded_types.emplace_back(get_media_type(type));

		const auto register_filter = [&excluded_types](
			libecap::shared_ptr<ExifAdapter::MetadataFilter> filter,
			const char* name) {
			if (filter->DisableMimeTypes(excluded_types) != 0) {
				ExifAdapter::Log(libecap::flXaction | libecap::ilDebug)
					<< "registered " << name;
				registry.RegisterFilter(std::move(filter));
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
	const std::vector<std::string>& excluded_types =
		ExifAdapter::Config::GetConfig()->GetExcludedTypes();
	const std::string media_type = get_media_type(type);

	for (const auto& excluded_type : excluded_types)
		if (get_media_type(excluded_type) == media_type)
			return true;

	return false;
}

using namespace ExifAdapter;

//------------------------------------------------------------------------------
libecap::shared_ptr<MetadataFilter> MetadataFilterFactory::CreateFilter(const std::string& mime_type)
{
	static const std::string octet_stream = "application/octet-stream";
	static const std::string multipart_form_data = "multipart/form-data";
	const std::string media_type = get_media_type(mime_type);

	if (media_type.empty() || media_type == multipart_form_data)
		return libecap::shared_ptr<MetadataFilter>();

	if (media_type == octet_stream) {
		if (IsMimeTypeExcluded(media_type))
			return libecap::shared_ptr<MetadataFilter>();

		Log(libecap::flXaction | libecap::ilDebug)
			<< "creating runtime metadata filter for "
			<< octet_stream << " mime type";

		return libecap::shared_ptr<MetadataFilter>(new RuntimeMetadataFilter());
	}

	const auto& filters = GetFilterRegistry().GetFilters();

	for (const auto& filter : filters)
		if (filter->IsMimeTypeSupported(media_type))
			return filter;

	if (IsMimeTypeExcluded(media_type))
		return libecap::shared_ptr<MetadataFilter>();

	Log(libecap::flXaction | libecap::ilDebug)
		<< "no metadata filter registered for MIME type "
		<< mime_type << "; bypassing content";

	return libecap::shared_ptr<MetadataFilter>();
}

//------------------------------------------------------------------------------
bool MetadataFilterFactory::IsMimeTypeSupported(const std::string& mime_type)
{
	static const std::string multipart_form_data = "multipart/form-data";
	static const std::string octet_stream = "application/octet-stream";
	const std::string media_type = get_media_type(mime_type);

	if (media_type == multipart_form_data || media_type == octet_stream)
		return !IsMimeTypeExcluded(media_type);

	const auto& filters = GetFilterRegistry().GetFilters();

	for (const auto& filter : filters)
		if (filter->IsMimeTypeSupported(media_type))
			return true;

	return false;
}

//------------------------------------------------------------------------------
const MetadataFilterFactory::MetadataFilterList& MetadataFilterFactory::GetFilters()
{
	return GetFilterRegistry().GetFilters();
}

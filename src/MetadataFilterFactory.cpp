#include "MetadataFilterFactory.hpp"

#include <algorithm>
#include <cctype>
#include <mutex>
#include <utility>

#include "Config.hpp"
#include "Constants.hpp"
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
	FilterRegistry() : ready(false) {}

	void SetReady() { ready = true; }
	bool IsReady() const { return ready; }

	void RegisterFilter(libecap::shared_ptr<ExifAdapter::MetadataFilter> filter)
	{
		filters.emplace_back(std::move(filter));
	}

	const ExifAdapter::MetadataFilterFactory::MetadataFilterList& GetFilters()
	{
		return filters;
	}

	void Clear()
	{
		filters.clear();
	}

private:
	ExifAdapter::MetadataFilterFactory::MetadataFilterList filters;
	bool ready;
};

static FilterRegistry& GetFilterRegistry()
{
	static FilterRegistry registry;
	static std::once_flag initialization;

	std::call_once(initialization, [] {
		try {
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
			registry.SetReady();
		} catch (...) {
			registry.Clear();
			ExifAdapter::Log(libecap::flXaction | libecap::ilNormal)
				<< "failed to initialize metadata filters; bypassing content";
		}
	});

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
	const std::string media_type = get_media_type(mime_type);

	if (media_type.empty() || media_type == Constants::MULTIPART_FORM_DATA_MIME_TYPE)
		return libecap::shared_ptr<MetadataFilter>();

	if (media_type == Constants::OCTET_STREAM_MIME_TYPE) {
		if (!GetFilterRegistry().IsReady() || IsMimeTypeExcluded(media_type))
			return libecap::shared_ptr<MetadataFilter>();

		Log(libecap::flXaction | libecap::ilDebug)
			<< "creating runtime metadata filter for "
			<< Constants::OCTET_STREAM_MIME_TYPE << " mime type";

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
	const std::string media_type = get_media_type(mime_type);

	if (media_type == Constants::MULTIPART_FORM_DATA_MIME_TYPE)
		return GetFilterRegistry().IsReady() && !IsMimeTypeExcluded(media_type);
	if (media_type == Constants::OCTET_STREAM_MIME_TYPE)
		return GetFilterRegistry().IsReady() && !IsMimeTypeExcluded(media_type);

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

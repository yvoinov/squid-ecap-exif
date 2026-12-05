#include "OpenXmlMetadataFilter.hpp"

#include <cstring>

#include "zip.h"

#include "Log.hpp"

static const char *core_xml_data = "<?xml version=\"1.0\" encoding=\"UTF-8\" standalone=\"yes\"?><cp:coreProperties xmlns:cp=\"http://schemas.openxmlformats.org/package/2006/metadata/core-properties\" xmlns:dc=\"http://purl.org/dc/elements/1.1/\" xmlns:dcterms=\"http://purl.org/dc/terms/\" xmlns:xsi=\"http://www.w3.org/2001/XMLSchema-instance\"></cp:coreProperties>";

using namespace ExifAdapter;

//------------------------------------------------------------------------------
OpenXmlMetadataFilter::OpenXmlMetadataFilter()
{
	mime_types.push_back("application/vnd.openxmlformats-officedocument.wordprocessingml.document");
	mime_types.push_back("application/vnd.openxmlformats-officedocument.spreadsheetml.sheet");
	mime_types.push_back("application/vnd.openxmlformats-officedocument.presentationml.presentation");
}

//------------------------------------------------------------------------------
OpenXmlMetadataFilter::~OpenXmlMetadataFilter()
{
}

//------------------------------------------------------------------------------
void OpenXmlMetadataFilter::ProcessFile(const std::string& path)
{
	Log(libecap::flXaction | libecap::ilDebug)
		<< "applying filter to openxml file";

	zip_t* archive = zip_open(path.c_str(), ZIP_CHECKCONS, nullptr);
	if (!archive) throw MetadataFilter::Exception("Failed to open zip file");

	try {
		if (!CanProcess(archive))
			throw MetadataFilter::Exception("Not a openxml file");

		const zip_int64_t core_xml_index = zip_name_locate(
			archive,
			"docProps/core.xml",
			ZIP_FL_NOCASE);

		if (core_xml_index < 0)
			throw MetadataFilter::Exception("Failed to locate core.xml");

		zip_source_t* core_xml_source = zip_source_buffer(
			archive,
			core_xml_data,
			std::strlen(core_xml_data),
			0);

		if (!core_xml_source)
			throw MetadataFilter::Exception(
				"Failed to create new core.xml source");

		if (zip_file_replace(
				archive,
				static_cast<zip_uint64_t>(core_xml_index),
				core_xml_source,
				0) < 0) {
			zip_source_free(core_xml_source);
			throw MetadataFilter::Exception(
				"Failed to replace core.xml file");
		}

		if (zip_close(archive) < 0)
			throw MetadataFilter::Exception("Failed to write changes");

		archive = nullptr;
	} catch (...) {
		if (archive) zip_discard(archive);
		throw;
	}
}

//------------------------------------------------------------------------------
void OpenXmlMetadataFilter::ProcessMemory(std::uint8_t** buffer, libecap::size_type* size)
{
	static_cast<void>(buffer);
	static_cast<void>(size);
	throw MetadataFilter::Exception("filter can't process in memory");
}

//------------------------------------------------------------------------------
bool OpenXmlMetadataFilter::CanProcess(const std::string& path) const
{
	zip_t* archive = zip_open(path.c_str(), 0, nullptr);
	if (!archive)
		return false;

	const bool can_process = CanProcess(archive);

	zip_discard(archive);

	return can_process;
}

//------------------------------------------------------------------------------
bool OpenXmlMetadataFilter::CanProcess(std::uint8_t* buffer, libecap::size_type size) const
{
	static_cast<void>(buffer);
	static_cast<void>(size);
	return false;
}

//------------------------------------------------------------------------------
bool OpenXmlMetadataFilter::SupportsInMemoryProcessing() const
{
	return false;
}

//------------------------------------------------------------------------------
bool OpenXmlMetadataFilter::CanProcess(zip_t* archive) const
{
	return zip_name_locate(
		archive,
		"[Content_Types].xml",
		ZIP_FL_NOCASE) >= 0 &&
		zip_name_locate(
			archive,
			"docProps/core.xml",
			ZIP_FL_NOCASE) >= 0;
}

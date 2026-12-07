#include "OpenXmlMetadataFilter.hpp"

#include <cstring>

#include "zip.h"

#include "Log.hpp"
#include "MappedZipArchive.hpp"

static const char *core_xml_data = "<?xml version=\"1.0\" encoding=\"UTF-8\" standalone=\"yes\"?><cp:coreProperties xmlns:cp=\"http://schemas.openxmlformats.org/package/2006/metadata/core-properties\" xmlns:dc=\"http://purl.org/dc/elements/1.1/\" xmlns:dcterms=\"http://purl.org/dc/terms/\" xmlns:xsi=\"http://www.w3.org/2001/XMLSchema-instance\"></cp:coreProperties>";
static const char *app_xml_data = "<?xml version=\"1.0\" encoding=\"UTF-8\" standalone=\"yes\"?><Properties xmlns=\"http://schemas.openxmlformats.org/officeDocument/2006/extended-properties\" xmlns:vt=\"http://schemas.openxmlformats.org/officeDocument/2006/docPropsVTypes\"></Properties>";
static const char *custom_xml_data = "<?xml version=\"1.0\" encoding=\"UTF-8\" standalone=\"yes\"?><Properties xmlns=\"http://schemas.openxmlformats.org/officeDocument/2006/custom-properties\" xmlns:vt=\"http://schemas.openxmlformats.org/officeDocument/2006/docPropsVTypes\"></Properties>";

using namespace ExifAdapter;

//------------------------------------------------------------------------------
OpenXmlMetadataFilter::OpenXmlMetadataFilter() {
	mime_types.push_back("application/vnd.openxmlformats-officedocument.wordprocessingml.document");
	mime_types.push_back("application/vnd.openxmlformats-officedocument.spreadsheetml.sheet");
	mime_types.push_back("application/vnd.openxmlformats-officedocument.presentationml.presentation");
}

//------------------------------------------------------------------------------
OpenXmlMetadataFilter::~OpenXmlMetadataFilter() {}

//------------------------------------------------------------------------------
void OpenXmlMetadataFilter::ProcessFile(const std::string& path)
{
	Log(libecap::flXaction | libecap::ilDebug)
		<< "applying filter to openxml file";

	try {
		MappedZipArchive mapped_archive(path, ZIP_CHECKCONS);
		zip_t* archive = mapped_archive.Get();
		if (!CanProcess(archive))
			throw MetadataFilter::Exception("Not a openxml file");

		zip_source_t* metadata_source = nullptr;
		const zip_int64_t core_xml_index = zip_name_locate(
			archive,
			"docProps/core.xml",
			ZIP_FL_NOCASE);
		if (core_xml_index >= 0) {
			metadata_source = zip_source_buffer(
				archive, core_xml_data,
				std::strlen(core_xml_data), 0);
			if (!metadata_source)
				throw MetadataFilter::Exception("Failed to create metadata source");

			if (zip_file_replace(
					archive, static_cast<zip_uint64_t>(core_xml_index),
					metadata_source, 0) == -1) {
				zip_source_free(metadata_source);
				throw MetadataFilter::Exception("Failed to replace core.xml file");
			}
		}

		const zip_int64_t app_xml_index = zip_name_locate(
			archive, "docProps/app.xml", ZIP_FL_NOCASE);
		if (app_xml_index >= 0) {
			metadata_source = zip_source_buffer(
				archive, app_xml_data, std::strlen(app_xml_data), 0);
			if (!metadata_source)
				throw MetadataFilter::Exception("Failed to create extended metadata source");

			if (zip_file_replace(
					archive, static_cast<zip_uint64_t>(app_xml_index),
					metadata_source, 0) == -1) {
				zip_source_free(metadata_source);
				throw MetadataFilter::Exception("Failed to replace app.xml file");
			}
		}

		const zip_int64_t custom_xml_index = zip_name_locate(
			archive, "docProps/custom.xml",	ZIP_FL_NOCASE);
		if (custom_xml_index >= 0) {
			metadata_source = zip_source_buffer(
				archive, custom_xml_data, std::strlen(custom_xml_data),	0);
			if (!metadata_source)
				throw MetadataFilter::Exception("Failed to create custom metadata source");

			if (zip_file_replace(
					archive, static_cast<zip_uint64_t>(custom_xml_index),
					metadata_source, 0) == -1) {
				zip_source_free(metadata_source);
				throw MetadataFilter::Exception("Failed to replace custom.xml file");
			}
		}

		mapped_archive.Close();
	} catch (const MetadataFilter::Exception&) {
		throw;
	} catch (const std::exception& error) {
		throw MetadataFilter::Exception(error.what());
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
	try {
		MappedZipArchive mapped_archive(path, 0);
		return CanProcess(mapped_archive.Get());
	} catch (const std::exception&) {
		return false;
	}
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
		archive, "[Content_Types].xml",	ZIP_FL_NOCASE) >= 0 &&
		(zip_name_locate(archive, "word/document.xml", ZIP_FL_NOCASE) >= 0 ||
		 zip_name_locate(archive, "xl/workbook.xml", ZIP_FL_NOCASE) >= 0 ||
		 zip_name_locate(archive, "ppt/presentation.xml", ZIP_FL_NOCASE) >= 0);
}

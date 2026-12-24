#include "OpenXmlMetadataFilter.hpp"

#include <cstring>
#include <exception>

#include "zip.h"

#include "Constants.hpp"
#include "Log.hpp"
#include "MappedZipArchive.hpp"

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
bool OpenXmlMetadataFilter::ProcessFile(const std::string& path, std::string& error)
{
	Log(libecap::flXaction | libecap::ilDebug)
		<< "applying filter to openxml file";

	try {
		MappedZipArchive mapped_archive(path, ZIP_CHECKCONS, error);
		if (!mapped_archive.IsValid()) return false;
		zip_t* archive = mapped_archive.Get();
		if (!CanProcess(archive)) {
			error = "Not an openxml file";
			return false;
		}

		zip_source_t* metadata_source = nullptr;
		const zip_int64_t core_xml_index = zip_name_locate(
			archive, "docProps/core.xml", ZIP_FL_NOCASE);
		if (core_xml_index >= 0) {
			metadata_source = zip_source_buffer(
				archive, Constants::OOXML_CORE_XML_DATA,
				std::strlen(Constants::OOXML_CORE_XML_DATA), 0);
			if (!metadata_source) {
				error = "Failed to create metadata source";
				return false;
			}

			if (zip_file_replace(
					archive, static_cast<zip_uint64_t>(core_xml_index),
					metadata_source, 0) == -1) {
				zip_source_free(metadata_source);
				error = "Failed to replace core.xml file";
				return false;
			}
		}

		const zip_int64_t app_xml_index = zip_name_locate(
			archive, "docProps/app.xml", ZIP_FL_NOCASE);
		if (app_xml_index >= 0) {
			metadata_source = zip_source_buffer(
				archive, Constants::OOXML_APP_XML_DATA,
				std::strlen(Constants::OOXML_APP_XML_DATA), 0);
			if (!metadata_source) {
				error = "Failed to create extended metadata source";
				return false;
			}

			if (zip_file_replace(
					archive, static_cast<zip_uint64_t>(app_xml_index),
					metadata_source, 0) == -1) {
				zip_source_free(metadata_source);
				error = "Failed to replace app.xml file";
				return false;
			}
		}

		const zip_int64_t custom_xml_index = zip_name_locate(
			archive, "docProps/custom.xml", ZIP_FL_NOCASE);
		if (custom_xml_index >= 0) {
			metadata_source = zip_source_buffer(
				archive, Constants::OOXML_CUSTOM_XML_DATA,
				std::strlen(Constants::OOXML_CUSTOM_XML_DATA), 0);
			if (!metadata_source) {
				error = "Failed to create custom metadata source";
				return false;
			}

			if (zip_file_replace(
					archive, static_cast<zip_uint64_t>(custom_xml_index),
					metadata_source, 0) == -1) {
				zip_source_free(metadata_source);
				error = "Failed to replace custom.xml file";
				return false;
			}
		}

		if (!mapped_archive.Close(error)) return false;
	} catch (const std::exception& exception) {
		error = exception.what();
		return false;
	} catch (...) {
		error = "unknown error while processing OpenXML file";
		return false;
	}

	return true;
}

//------------------------------------------------------------------------------
bool OpenXmlMetadataFilter::ProcessMemory(std::uint8_t**, libecap::size_type*, std::string& error)
{
	error = "filter cannot process in memory";
	return false;
}

//------------------------------------------------------------------------------
bool OpenXmlMetadataFilter::CanProcess(const std::string& path) const
{
	try {
		std::string error;
		MappedZipArchive mapped_archive(path, 0, error);
		return mapped_archive.IsValid() && CanProcess(mapped_archive.Get());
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

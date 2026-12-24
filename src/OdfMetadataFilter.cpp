#include "OdfMetadataFilter.hpp"

#include <cstring>
#include <exception>
#include <array>

#include "zip.h"

#include "Constants.hpp"
#include "Log.hpp"
#include "MappedZipArchive.hpp"

using namespace ExifAdapter;

//------------------------------------------------------------------------------
OdfMetadataFilter::OdfMetadataFilter() {
	mime_types.push_back("application/vnd.oasis.opendocument.text");
	mime_types.push_back("application/vnd.oasis.opendocument.presentation");
	mime_types.push_back("application/vnd.oasis.opendocument.spreadsheet");
	mime_types.push_back("application/vnd.oasis.opendocument.graphics");
}

//------------------------------------------------------------------------------
OdfMetadataFilter::~OdfMetadataFilter() {}

//------------------------------------------------------------------------------
bool OdfMetadataFilter::ProcessFile(const std::string& path, std::string& error)
{
	Log(libecap::flXaction | libecap::ilDebug)
		<< "applying filter to odf file";

	try {
		MappedZipArchive mapped_archive(path, ZIP_CHECKCONS, error);
		if (!mapped_archive.IsValid()) return false;
		zip_t* archive = mapped_archive.Get();
		if (!CanProcess(archive)) {
			error = "Not an odf file";
			return false;
		}

		const zip_int64_t meta_xml_index = zip_name_locate(
			archive, "meta.xml", ZIP_FL_NOCASE);
		if (meta_xml_index < 0) {
			error = "Failed to locate metadata entry";
			return false;
		}

		zip_source_t* metadata_source = zip_source_buffer(
			archive, Constants::ODF_META_XML_DATA,
			std::strlen(Constants::ODF_META_XML_DATA), 0);
		if (!metadata_source) {
			error = "Failed to create metadata source";
			return false;
		}

		if (zip_file_replace(
				archive, static_cast<zip_uint64_t>(meta_xml_index), metadata_source, 0) == -1) {
			zip_source_free(metadata_source);
			error = "Failed to replace meta.xml file";
			return false;
		}

		if (!mapped_archive.Close(error)) return false;
	} catch (const std::exception& exception) {
		error = exception.what();
		return false;
	} catch (...) {
		error = "unknown error while processing ODF file";
		return false;
	}

	return true;
}

//------------------------------------------------------------------------------
bool OdfMetadataFilter::ProcessMemory(std::uint8_t**, libecap::size_type*, std::string& error)
{
	error = "filter cannot process in memory";
	return false;
}

//------------------------------------------------------------------------------
bool OdfMetadataFilter::CanProcess(const std::string& path) const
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
bool OdfMetadataFilter::CanProcess(std::uint8_t* buffer, libecap::size_type size) const
{
	static_cast<void>(buffer);
	static_cast<void>(size);
	return false;
}

//------------------------------------------------------------------------------
bool OdfMetadataFilter::SupportsInMemoryProcessing() const
{
	return false;
}

//------------------------------------------------------------------------------
bool OdfMetadataFilter::CanProcess(zip_t* archive) const
{
	zip_file_t* mimetype_file = zip_fopen(
		archive, "mimetype", ZIP_FL_NOCASE);

	if (!mimetype_file) return false;

	std::array<char, 100> buffer = {};

	const zip_int64_t bytes_read = zip_fread(
		mimetype_file, buffer.data(), buffer.size());

	const int close_result = zip_fclose(mimetype_file);

	if (bytes_read < 0 || close_result < 0)	return false;

	const std::string mimetype(
		buffer.data(), static_cast<std::size_t>(bytes_read));

	return IsMimeTypeSupported(mimetype);
}

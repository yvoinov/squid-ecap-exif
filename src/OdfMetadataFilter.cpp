#include "OdfMetadataFilter.hpp"

#include <cstring>
#include <array>

#include "zip.h"

#include "Log.hpp"

static const char *meta_xml_data = "<?xml version=\"1.0\" encoding=\"UTF-8\"?><office:document-meta xmlns:office=\"urn:oasis:names:tc:opendocument:xmlns:office:1.0\" xmlns:xlink=\"http://www.w3.org/1999/xlink\" xmlns:dc=\"http://purl.org/dc/elements/1.1/\" xmlns:meta=\"urn:oasis:names:tc:opendocument:xmlns:meta:1.0\" xmlns:ooo=\"http://openoffice.org/2004/office\" xmlns:grddl=\"http://www.w3.org/2003/g/data-view#\" office:version=\"1.2\"></office:document-meta>";

using namespace ExifAdapter;

//------------------------------------------------------------------------------
OdfMetadataFilter::OdfMetadataFilter()
{
	mime_types.push_back("application/vnd.oasis.opendocument.text");
	mime_types.push_back("application/vnd.oasis.opendocument.presentation");
	mime_types.push_back("application/vnd.oasis.opendocument.spreadsheet");
	mime_types.push_back("application/vnd.oasis.opendocument.graphics");
}

//------------------------------------------------------------------------------
OdfMetadataFilter::~OdfMetadataFilter()
{
}

//------------------------------------------------------------------------------
void OdfMetadataFilter::ProcessFile(const std::string& path)
{
	Log(libecap::flXaction | libecap::ilDebug)
		<< "applying filter to odf file";

	zip_t* archive = zip_open(path.c_str(), ZIP_CHECKCONS, nullptr);
	if (!archive)
		throw MetadataFilter::Exception("Failed to open zip file");

	try {
		if (!CanProcess(archive))
			throw MetadataFilter::Exception("Not a odf file");

		const zip_int64_t meta_xml_index =
			zip_name_locate(archive, "meta.xml", ZIP_FL_NOCASE);

		if (meta_xml_index < 0)
			throw MetadataFilter::Exception("Failed to locate meta.xml");

		zip_source_t* meta_xml_source = zip_source_buffer(
			archive,
			meta_xml_data,
			std::strlen(meta_xml_data),
			0);

		if (!meta_xml_source)
			throw MetadataFilter::Exception(
				"Failed to create new meta.xml source");

		if (zip_file_replace(
				archive,
				static_cast<zip_uint64_t>(meta_xml_index),
				meta_xml_source,
				0) == -1) {
			zip_source_free(meta_xml_source);
			throw MetadataFilter::Exception(
				"Failed to replace meta.xml file");
		}

		if (zip_close(archive) == -1)
			throw MetadataFilter::Exception("Failed to write changes");

		archive = nullptr;
	}
	catch (...) {
		if (archive)
			zip_discard(archive);
		throw;
	}
}

//------------------------------------------------------------------------------
void OdfMetadataFilter::ProcessMemory(std::uint8_t** buffer, libecap::size_type* size)
{
	static_cast<void>(buffer);
	static_cast<void>(size);
	throw MetadataFilter::Exception("filter can't process in memory");
}

//------------------------------------------------------------------------------
bool OdfMetadataFilter::CanProcess(const std::string& path) const
{
	zip_t* archive = zip_open(path.c_str(), 0, nullptr);
	if (!archive)
		return false;

	const bool can_process = CanProcess(archive);

	zip_discard(archive);

	return can_process;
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
		archive,
		"mimetype",
		ZIP_FL_NOCASE);

	if (!mimetype_file)
		return false;

	std::array<char, 100> buffer = {};

	const zip_int64_t bytes_read = zip_fread(
		mimetype_file,
		buffer.data(),
		buffer.size());

	const int close_result = zip_fclose(mimetype_file);

	if (bytes_read < 0 || close_result < 0)
		return false;

	const std::string mimetype(
		buffer.data(),
		static_cast<std::size_t>(bytes_read));

	return IsMimeTypeSupported(mimetype);
}

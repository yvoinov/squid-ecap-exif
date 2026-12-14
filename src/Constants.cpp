#include "Constants.hpp"

namespace ExifAdapter {

namespace Constants {

// mkstemp(3) template: the final six X characters are replaced by a unique suffix.
const char* default_tmp_filename_format = "/tmp/exif-ecap-XXXXXX";

// MIME multipart framing strings (RFC 2046).
const std::string CRLF("\r\n");
const std::string HEADER_END("\r\n\r\n");
const std::string CLOSING("--");
const std::string TRAILER("--\r\n");
const char* BOUNDARY_PARAMETER_NAME = "boundary";

// Generic binary MIME type (RFC 2046), form-upload MIME type (RFC 7578), and
// the HTTP Content-Type field name (RFC 9110).
const char* OCTET_STREAM_MIME_TYPE = "application/octet-stream";
const char* MULTIPART_FORM_DATA_MIME_TYPE = "multipart/form-data";
const char* CONTENT_TYPE_HEADER_NAME = "content-type";

// MP4 container atom types from ISO/IEC 14496-12 plus the QuickTime wave atom.
// ADOBE_XMP_UUID identifies the Adobe XMP metadata atom.
const std::array<std::uint8_t, 16> ADOBE_XMP_UUID = {{
	0xbe, 0x7a, 0xcf, 0xcb, 0x97, 0xa9, 0x42, 0xe8,
	0x9c, 0x71, 0x99, 0x94, 0x91, 0xe3, 0xaf, 0xac
}};
const std::array<const char*, 13> MP4_CONTAINER_TYPES = {{
	"moov", "trak", "mdia", "minf", "stbl", "edts", "dinf",
	"mvex", "moof", "traf", "mfra", "tref", "wave"
}};

// PDF file signature specified by the PDF document format (ISO 32000).
const char* PDF_FILE_HEADER = "%PDF-";

// Empty replacement payloads for ODF meta.xml and OOXML docProps/core.xml,
// docProps/app.xml, and docProps/custom.xml package parts.
const char* ODF_META_XML_DATA = "<?xml version=\"1.0\" encoding=\"UTF-8\"?><office:document-meta xmlns:office=\"urn:oasis:names:tc:opendocument:xmlns:office:1.0\" xmlns:xlink=\"http://www.w3.org/1999/xlink\" xmlns:dc=\"http://purl.org/dc/elements/1.1/\" xmlns:meta=\"urn:oasis:names:tc:opendocument:xmlns:meta:1.0\" xmlns:ooo=\"http://openoffice.org/2004/office\" xmlns:grddl=\"http://www.w3.org/2003/g/data-view#\" office:version=\"1.2\"></office:document-meta>";
const char* OOXML_CORE_XML_DATA = "<?xml version=\"1.0\" encoding=\"UTF-8\" standalone=\"yes\"?><cp:coreProperties xmlns:cp=\"http://schemas.openxmlformats.org/package/2006/metadata/core-properties\" xmlns:dc=\"http://purl.org/dc/elements/1.1/\" xmlns:dcterms=\"http://purl.org/dc/terms/\" xmlns:xsi=\"http://www.w3.org/2001/XMLSchema-instance\"></cp:coreProperties>";
const char* OOXML_APP_XML_DATA = "<?xml version=\"1.0\" encoding=\"UTF-8\" standalone=\"yes\"?><Properties xmlns=\"http://schemas.openxmlformats.org/officeDocument/2006/extended-properties\" xmlns:vt=\"http://schemas.openxmlformats.org/officeDocument/2006/docPropsVTypes\"></Properties>";
const char* OOXML_CUSTOM_XML_DATA = "<?xml version=\"1.0\" encoding=\"UTF-8\" standalone=\"yes\"?><Properties xmlns=\"http://schemas.openxmlformats.org/officeDocument/2006/custom-properties\" xmlns:vt=\"http://schemas.openxmlformats.org/officeDocument/2006/docPropsVTypes\"></Properties>";

}

}

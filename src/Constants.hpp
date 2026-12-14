#ifndef EXIF_ADAPTER_CONSTANTS_HPP
#define EXIF_ADAPTER_CONSTANTS_HPP

#include <array>
#include <cstddef>
#include <cstdint>
#include <string>

#include <libecap/common/area.h>

namespace ExifAdapter {

namespace Constants {

// Adapter configuration defaults. The temporary-file template follows mkstemp(3):
// the final six characters must be X so the system can replace them uniquely.
extern const char* default_tmp_filename_format;
// Project default in-memory threshold; larger request bodies use temporary files.
constexpr std::uint64_t default_memory_filesize_limit = 512 * 1024;

// Worker-pool limits and asynchronous host-event polling interval.
// The worker limit is also the upper bound accepted by the workers configuration option.
constexpr std::size_t max_worker_count = 64;
// Polling interval used by Service::suspend() while asynchronous work is outstanding.
constexpr long async_event_poll_interval_usec = 10000;

// Internal adapter cap for the size of one adapted-body chunk returned to the eCAP host.
constexpr libecap::size_type max_ab_content_size = 32 * 1024;

// Internal adaptive mmap window sizes: start at 64 KiB and grow up to 1 MiB on sequential reads.
constexpr std::size_t initial_window_size = 64 * 1024;
constexpr std::size_t max_window_size = 1024 * 1024;

// MIME multipart framing strings (RFC 2046): CRLF line endings, header separator,
// closing-boundary marker, final trailer, and the boundary parameter name.
extern const std::string CRLF;
extern const std::string HEADER_END;
extern const std::string CLOSING;
extern const std::string TRAILER;
extern const char* BOUNDARY_PARAMETER_NAME;
// Compile-time length of the multipart boundary parameter name.
constexpr std::size_t boundary_parameter_name_size = sizeof("boundary") - 1;

// Generic binary MIME type (RFC 2046), form-upload MIME type (RFC 7578), and
// the HTTP Content-Type field name (RFC 9110).
extern const char* OCTET_STREAM_MIME_TYPE;
extern const char* MULTIPART_FORM_DATA_MIME_TYPE;
extern const char* CONTENT_TYPE_HEADER_NAME;
// Compile-time length of the HTTP Content-Type field name.
constexpr std::size_t content_type_header_name_size = sizeof("content-type") - 1;

// MP4 container atom types from ISO/IEC 14496-12 plus the QuickTime wave atom.
// ADOBE_XMP_UUID identifies the Adobe XMP metadata atom.
extern const std::array<std::uint8_t, 16> ADOBE_XMP_UUID;
extern const std::array<const char*, 13> MP4_CONTAINER_TYPES;

// PDF file signature specified by the PDF document format (ISO 32000).
extern const char* PDF_FILE_HEADER;
// Compile-time length of the PDF file signature.
constexpr std::size_t pdf_file_header_size = sizeof("%PDF-") - 1;

// Empty replacement payloads for ODF meta.xml and OOXML docProps/core.xml,
// docProps/app.xml, and docProps/custom.xml package parts.
extern const char* ODF_META_XML_DATA;
extern const char* OOXML_CORE_XML_DATA;
extern const char* OOXML_APP_XML_DATA;
extern const char* OOXML_CUSTOM_XML_DATA;

// ECAP_SERVICE_NAME is generated from configure.ac into autoconf.h; it is a
// build-time service identifier rather than a source-level constant.

}

}

#endif

#include "PdfMetadataFilter.hpp"

#include <cstdlib>
#include <cstring>
#include <cstdint>
#include <limits>
#include <stdexcept>
#include <cerrno>
#include <string>

#include <fcntl.h>
#include <sys/mman.h>
#include <sys/stat.h>
#include <unistd.h>

#include <podofo/podofo.h>

#include "Constants.hpp"
#include "Log.hpp"

static void StripMetadata(PoDoFo::PdfMemDocument* document)
{
	if (auto* metadata = document->GetMetadata())
		if (auto* stream = metadata->GetStream())
			stream->Set("");

	if (auto* info = document->GetInfo()) {
		const PoDoFo::PdfString empty;

		if (!info->GetAuthor().GetStringUtf8().empty())
			info->SetAuthor(empty);
		if (!info->GetCreator().GetStringUtf8().empty())
			info->SetCreator(empty);
		if (!info->GetKeywords().GetStringUtf8().empty())
			info->SetKeywords(empty);
		if (!info->GetSubject().GetStringUtf8().empty())
			info->SetSubject(empty);
		if (!info->GetTitle().GetStringUtf8().empty())
			info->SetTitle(empty);
		if (!info->GetProducer().GetStringUtf8().empty())
			info->SetProducer(empty);
	}
}


using namespace ExifAdapter;

namespace {

class MappedInput {
public:
	explicit MappedInput(const std::string& path)
		: fd(::open(path.c_str(), O_RDONLY)), mapping(MAP_FAILED), size(0) {
		if (fd == -1)
			throw MetadataFilter::Exception(
				std::string("Failed to open PDF file: ") + std::strerror(errno));

		struct stat statbuf;
		if (::fstat(fd, &statbuf) == -1 || statbuf.st_size <= 0 ||
			static_cast<std::uintmax_t>(statbuf.st_size) >
				static_cast<std::uintmax_t>(std::numeric_limits<std::size_t>::max()) ||
			statbuf.st_size > std::numeric_limits<long>::max()) {
			const int error = errno;
			::close(fd);
			fd = -1;
			throw MetadataFilter::Exception(
				std::string("Invalid PDF file size: ") + std::strerror(error));
		}

		size = static_cast<std::size_t>(statbuf.st_size);
		mapping = ::mmap(nullptr, size, PROT_READ, MAP_PRIVATE, fd, 0);
		if (mapping == MAP_FAILED) {
			const int error = errno;
			::close(fd);
			fd = -1;
			throw MetadataFilter::Exception(
				std::string("Failed to map PDF file: ") + std::strerror(error));
		}
	}

	~MappedInput() {
		Close();
	}

	const char* Data() const
	{
		return static_cast<const char*>(mapping);
	}

	std::size_t Size() const
	{
		return size;
	}

	void Close()
	{
		if (mapping != MAP_FAILED) {
			::munmap(mapping, size);
			mapping = MAP_FAILED;
		}
		if (fd != -1) {
			::close(fd);
			fd = -1;
		}
	}

private:
	int fd;
	void* mapping;
	std::size_t size;
};

bool has_pdf_header(const char* data, std::size_t size)
{
	const std::size_t header_size = Constants::pdf_file_header_size;
	const std::size_t scan_size = size < 1024 ? size : 1024;

	if (!data || scan_size < header_size)
		return false;

	for (std::size_t i = 0; i <= scan_size - header_size; ++i)
		if (std::memcmp(data + i, Constants::PDF_FILE_HEADER, header_size) == 0)
			return true;

	return false;
}

void WriteMappedFile(const std::string& path, const char* data,	std::size_t size)
{
	if (size == 0 || static_cast<std::uintmax_t>(size) >
		static_cast<std::uintmax_t>(std::numeric_limits<off_t>::max()))
		throw MetadataFilter::Exception("Invalid PDF output size");

	const int fd = ::open(path.c_str(), O_RDWR);
	if (fd == -1)
		throw MetadataFilter::Exception(
			std::string("Failed to open PDF output: ") + std::strerror(errno));

	if (::ftruncate(fd, static_cast<off_t>(size)) == -1) {
		const int error = errno;
		::close(fd);
		throw MetadataFilter::Exception(
			std::string("Failed to resize PDF output: ") + std::strerror(error));
	}

	void* mapping = ::mmap(nullptr, size, PROT_READ | PROT_WRITE, MAP_SHARED, fd, 0);
	if (mapping == MAP_FAILED) {
		const int error = errno;
		::close(fd);
		throw MetadataFilter::Exception(
			std::string("Failed to map PDF output: ") + std::strerror(error));
	}

	std::memcpy(mapping, data, size);
	const int sync_result = ::msync(mapping, size, MS_SYNC);
	const int sync_error = errno;
	const int unmap_result = ::munmap(mapping, size);
	const int unmap_error = errno;
	const int close_result = ::close(fd);
	const int close_error = errno;

	if (sync_result == -1)
		throw MetadataFilter::Exception(
			std::string("Failed to sync PDF output: ") + std::strerror(sync_error));
	if (unmap_result == -1)
		throw MetadataFilter::Exception(
			std::string("Failed to unmap PDF output: ") + std::strerror(unmap_error));
	if (close_result == -1)
		throw MetadataFilter::Exception(
			std::string("Failed to close PDF output: ") + std::strerror(close_error));
}

}

//------------------------------------------------------------------------------
PdfMetadataFilter::PdfMetadataFilter() {
	mime_types.push_back("application/pdf");

	PoDoFo::PdfError::EnableDebug(false);
}

//------------------------------------------------------------------------------
PdfMetadataFilter::~PdfMetadataFilter() {}

//------------------------------------------------------------------------------
void PdfMetadataFilter::ProcessFile(const std::string& path)
{
	Log(libecap::flXaction | libecap::ilDebug)
		<< "applying filter to pdf file";

	try {
		PoDoFo::PdfRefCountedBuffer pdf_buffer;
		{
			// PoDoFo parses the mapped buffer synchronously; output is staged separately.
			MappedInput input(path);
			PoDoFo::PdfMemDocument document;
			document.LoadFromBuffer(input.Data(), static_cast<long>(input.Size()));
			StripMetadata(&document);

			PoDoFo::PdfOutputDevice output_device(&pdf_buffer);
			document.Write(&output_device);
		}

		const std::size_t output_size = pdf_buffer.GetSize();
		if (output_size == 0)
			throw MetadataFilter::Exception("PoDoFo produced an empty PDF");

		WriteMappedFile(path, pdf_buffer.GetBuffer(), output_size);
	} catch (const MetadataFilter::Exception&) {
		throw;
	} catch (const PoDoFo::PdfError& error) {
		throw MetadataFilter::Exception(error.what());
	} catch (const std::exception& error) {
		throw MetadataFilter::Exception(error.what());
	}
}

//------------------------------------------------------------------------------
void PdfMetadataFilter::ProcessMemory(std::uint8_t** buffer, libecap::size_type* size)
{
	Log(libecap::flXaction | libecap::ilDebug)
		<< "applying filter to pdf memory area";

	if (buffer == nullptr || size == nullptr || *buffer == nullptr || *size == 0)
		throw MetadataFilter::Exception("Invalid input buffer");

	try {
		PoDoFo::PdfMemDocument document;

		const char* data = reinterpret_cast<const char*>(*buffer);
		if (*size > static_cast<libecap::size_type>(
				std::numeric_limits<long>::max()))
			throw std::runtime_error("PDF buffer is too large");

		document.Load(data, static_cast<long>(*size));
		StripMetadata(&document);

		PoDoFo::PdfRefCountedBuffer pdf_buffer;
		PoDoFo::PdfOutputDevice output_device(&pdf_buffer);
		document.Write(&output_device);

		const std::size_t pdf_size = pdf_buffer.GetSize();

		if (pdf_size > static_cast<std::size_t>(*size)) {
			void* new_buffer = std::realloc(*buffer, pdf_size);
			if (!new_buffer)
				throw std::runtime_error("Failed to allocate memory");

			*buffer = static_cast<std::uint8_t*>(new_buffer);
		}

		std::memcpy(*buffer, pdf_buffer.GetBuffer(), pdf_size);
		*size = static_cast<libecap::size_type>(pdf_size);
	} catch (const PoDoFo::PdfError& e) {
		throw MetadataFilter::Exception(e.what());
	}
}

//------------------------------------------------------------------------------
bool PdfMetadataFilter::CanProcess(const std::string& path) const
{
	const int fd = ::open(path.c_str(), O_RDONLY);
	if (fd == -1)
		return false;

	char header[1024];
	std::size_t total_read = 0;

	while (total_read < sizeof(header)) {
		const ssize_t bytes_read = ::read(
			fd, header + total_read, sizeof(header) - total_read);

		if (bytes_read == -1) {
			if (errno == EINTR)
				continue;
			::close(fd);
			return false;
		}

		if (bytes_read == 0)
			break;

		total_read += static_cast<std::size_t>(bytes_read);
	}

	::close(fd);
	return has_pdf_header(header, total_read);
}

//------------------------------------------------------------------------------
bool PdfMetadataFilter::CanProcess(std::uint8_t* buffer, libecap::size_type size) const
{
	return has_pdf_header(reinterpret_cast<const char*>(buffer),
		static_cast<std::size_t>(size));
}

//------------------------------------------------------------------------------
bool PdfMetadataFilter::SupportsInMemoryProcessing() const
{
	return true;
}

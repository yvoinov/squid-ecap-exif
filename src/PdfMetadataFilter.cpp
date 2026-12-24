#include "PdfMetadataFilter.hpp"

#include <array>
#include <cstdlib>
#include <cstring>
#include <cstdint>
#include <limits>
#include <cerrno>
#include <string>
#include <exception>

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
	MappedInput(const std::string& path, std::string& error)
		: fd(::open(path.c_str(), O_RDONLY)), mapping(MAP_FAILED), size(0) {
		if (fd == -1) {
			error = std::string("Failed to open PDF file: ") + std::strerror(errno);
			return;
		}

		struct stat statbuf;
		if (::fstat(fd, &statbuf) == -1 || statbuf.st_size <= 0 ||
			static_cast<std::uintmax_t>(statbuf.st_size) >
				static_cast<std::uintmax_t>(std::numeric_limits<std::size_t>::max()) ||
			statbuf.st_size > std::numeric_limits<long>::max()) {
			const int system_error = errno;
			::close(fd);
			fd = -1;
			error = std::string("Invalid PDF file size: ") + std::strerror(system_error);
			return;
		}

		size = static_cast<std::size_t>(statbuf.st_size);
		mapping = ::mmap(nullptr, size, PROT_READ, MAP_PRIVATE, fd, 0);
		if (mapping == MAP_FAILED) {
			const int system_error = errno;
			::close(fd);
			fd = -1;
			error = std::string("Failed to map PDF file: ") + std::strerror(system_error);
		}
	}

	~MappedInput() { Close(); }
	bool IsValid() const { return mapping != MAP_FAILED; }
	const char* Data() const { return static_cast<const char*>(mapping); }
	std::size_t Size() const { return size; }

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
	if (!data || scan_size < header_size) return false;
	for (std::size_t i = 0; i <= scan_size - header_size; ++i)
		if (std::memcmp(data + i, Constants::PDF_FILE_HEADER, header_size) == 0)
			return true;
	return false;
}

bool WriteMappedFile(const std::string& path, const char* data,
	std::size_t size, std::string& error)
{
	if (size == 0 || static_cast<std::uintmax_t>(size) >
		static_cast<std::uintmax_t>(std::numeric_limits<off_t>::max())) {
		error = "Invalid PDF output size";
		return false;
	}

	const int fd = ::open(path.c_str(), O_RDWR);
	if (fd == -1) {
		error = std::string("Failed to open PDF output: ") + std::strerror(errno);
		return false;
	}

	if (::ftruncate(fd, static_cast<off_t>(size)) == -1) {
		const int system_error = errno;
		::close(fd);
		error = std::string("Failed to resize PDF output: ") + std::strerror(system_error);
		return false;
	}

	void* mapping = ::mmap(nullptr, size, PROT_READ | PROT_WRITE, MAP_SHARED, fd, 0);
	if (mapping == MAP_FAILED) {
		const int system_error = errno;
		::close(fd);
		error = std::string("Failed to map PDF output: ") + std::strerror(system_error);
		return false;
	}

	std::memcpy(mapping, data, size);
	const int sync_result = ::msync(mapping, size, MS_SYNC);
	const int sync_error = errno;
	const int unmap_result = ::munmap(mapping, size);
	const int unmap_error = errno;
	const int close_result = ::close(fd);
	const int close_error = errno;

	if (sync_result == -1) {
		error = std::string("Failed to sync PDF output: ") + std::strerror(sync_error);
		return false;
	}
	if (unmap_result == -1) {
		error = std::string("Failed to unmap PDF output: ") + std::strerror(unmap_error);
		return false;
	}
	if (close_result == -1) {
		error = std::string("Failed to close PDF output: ") + std::strerror(close_error);
		return false;
	}
	return true;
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
bool PdfMetadataFilter::ProcessFile(const std::string& path, std::string& error)
{
	Log(libecap::flXaction | libecap::ilDebug)
		<< "applying filter to pdf file";

	try {
		PoDoFo::PdfRefCountedBuffer pdf_buffer;
		{
			// PoDoFo parses the mapped buffer synchronously; output is staged separately.
			MappedInput input(path, error);
			if (!input.IsValid()) return false;

			PoDoFo::PdfMemDocument document;
			document.LoadFromBuffer(input.Data(), static_cast<long>(input.Size()));
			StripMetadata(&document);

			PoDoFo::PdfOutputDevice output_device(&pdf_buffer);
			document.Write(&output_device);
		}

		const std::size_t output_size = pdf_buffer.GetSize();
		if (output_size == 0) {
			error = "PoDoFo produced an empty PDF";
			return false;
		}
		return WriteMappedFile(path, pdf_buffer.GetBuffer(), output_size, error);
	} catch (const PoDoFo::PdfError& exception) {
		error = exception.what();
	} catch (const std::exception& exception) {
		error = exception.what();
	} catch (...) {
		error = "unknown PoDoFo error while processing PDF file";
	}
	return false;
}

//------------------------------------------------------------------------------
bool PdfMetadataFilter::ProcessMemory(std::uint8_t** buffer, libecap::size_type* size, std::string& error)
{
	Log(libecap::flXaction | libecap::ilDebug)
		<< "applying filter to pdf memory area";

	if (!buffer || !size || !*buffer || *size == 0) {
		error = "Invalid input buffer";
		return false;
	}

	if (*size > static_cast<libecap::size_type>(
			std::numeric_limits<long>::max())) {
		error = "PDF buffer is too large";
		return false;
	}

	try {
		PoDoFo::PdfMemDocument document;
		const char* data = reinterpret_cast<const char*>(*buffer);
		document.Load(data, static_cast<long>(*size));
		StripMetadata(&document);

		PoDoFo::PdfRefCountedBuffer pdf_buffer;
		PoDoFo::PdfOutputDevice output_device(&pdf_buffer);
		document.Write(&output_device);

		const std::size_t pdf_size = pdf_buffer.GetSize();
		if (pdf_size == 0 || static_cast<std::uintmax_t>(pdf_size) >
			static_cast<std::uintmax_t>(std::numeric_limits<libecap::size_type>::max())) {
			error = "Invalid processed PDF size";
			return false;
		}

		if (pdf_size > static_cast<std::size_t>(*size)) {
			void* new_buffer = std::realloc(*buffer, pdf_size);
			if (!new_buffer) {
				error = "Failed to allocate memory";
				return false;
			}
			*buffer = static_cast<std::uint8_t*>(new_buffer);
		}

		std::memcpy(*buffer, pdf_buffer.GetBuffer(), pdf_size);
		*size = static_cast<libecap::size_type>(pdf_size);
		return true;
	} catch (const PoDoFo::PdfError& exception) {
		error = exception.what();
	} catch (const std::exception& exception) {
		error = exception.what();
	} catch (...) {
		error = "unknown PoDoFo error while processing PDF buffer";
	}
	return false;
}

//------------------------------------------------------------------------------
bool PdfMetadataFilter::CanProcess(const std::string& path) const
{
	const int fd = ::open(path.c_str(), O_RDONLY);
	if (fd == -1)
		return false;

	std::array<char, 1024> header = {};
	std::size_t total_read = 0;

	while (total_read < header.size()) {
		const ssize_t bytes_read = ::read(
			fd, header.data() + total_read, header.size() - total_read);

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
	return has_pdf_header(header.data(), total_read);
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

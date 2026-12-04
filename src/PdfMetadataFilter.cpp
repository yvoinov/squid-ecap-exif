#include "PdfMetadataFilter.hpp"

#include <cstdlib>
#include <cstring>
#include <cstdint>
#include <limits>
#include <stdexcept>
#include <cerrno>

#include <unistd.h>

#include <podofo/podofo.h>

#include "Log.hpp"

static void StripMetadata(PoDoFo::PdfMemDocument* document)
{
	if (auto* metadata = document->GetMetadata()) {
		if (auto* stream = metadata->GetStream())
			stream->Set("");
	}

	if (auto* info = document->GetInfo()) {
		const PoDoFo::PdfString empty;

		info->SetAuthor(empty);
		info->SetCreator(empty);
		info->SetKeywords(empty);
		info->SetSubject(empty);
		info->SetTitle(empty);
		info->SetProducer(empty);
	}
}

using namespace ExifAdapter;

//------------------------------------------------------------------------------
PdfMetadataFilter::PdfMetadataFilter()
{
	mime_types.push_back("application/pdf");

	PoDoFo::PdfError::EnableDebug(false);
}

//------------------------------------------------------------------------------
PdfMetadataFilter::~PdfMetadataFilter()
{
}

//------------------------------------------------------------------------------
void PdfMetadataFilter::ProcessFile(const std::string& path)
{
	Log(libecap::flXaction | libecap::ilDebug)
		<< "applying filter to pdf file";

	try {
		PoDoFo::PdfMemDocument document(path.c_str());
		StripMetadata(&document);

		// PoDoFo can't read/write the same file.
		// Unlink it first; the file remains available for reading,
		// and a new file will be created for writing.
		if (::unlink(path.c_str()) == -1) {
			const std::string message =
				std::string("Failed to unlink temporary file: ") +
				std::strerror(errno);

			throw MetadataFilter::Exception(message);
		}

		document.Write(path.c_str());
	}
	catch (const PoDoFo::PdfError& e) {
		throw MetadataFilter::Exception(e.what());
	}
}

//------------------------------------------------------------------------------
void PdfMetadataFilter::ProcessMemory(std::uint8_t** buffer, int* size)
{
	Log(libecap::flXaction | libecap::ilDebug)
		<< "applying filter to pdf memory area";

	if (buffer == nullptr || size == nullptr ||
		*buffer == nullptr || *size <= 0)
		throw MetadataFilter::Exception("Invalid input buffer");

	try {
		PoDoFo::PdfMemDocument document;

		const char* data = reinterpret_cast<const char*>(*buffer);
		document.Load(data, *size);
		StripMetadata(&document);

		PoDoFo::PdfRefCountedBuffer pdf_buffer;
		PoDoFo::PdfOutputDevice output_device(&pdf_buffer);
		document.Write(&output_device);

		const std::size_t pdf_size = pdf_buffer.GetSize();

		if (pdf_size > static_cast<std::size_t>(
				std::numeric_limits<int>::max()))
			throw std::runtime_error("PDF buffer is too large");

		if (pdf_size > static_cast<std::size_t>(*size)) {
			void* new_buffer = std::realloc(*buffer, pdf_size);
			if (!new_buffer)
				throw std::runtime_error("Failed to allocate memory");

			*buffer = static_cast<std::uint8_t*>(new_buffer);
		}

		std::memcpy(*buffer, pdf_buffer.GetBuffer(), pdf_size);
		*size = static_cast<int>(pdf_size);
	}
	catch (const PoDoFo::PdfError& e) {
		throw MetadataFilter::Exception(e.what());
	}
}

//------------------------------------------------------------------------------
bool PdfMetadataFilter::CanProcess(const std::string& path) const
{
	try {
		PoDoFo::PdfMemDocument document(path.c_str());
	} catch (PoDoFo::PdfError& e) {
		return false;
	}

	return true;
}

//------------------------------------------------------------------------------
bool PdfMetadataFilter::CanProcess(std::uint8_t* buffer, int size) const
{
	try {
		PoDoFo::PdfMemDocument document;
		const char* data = reinterpret_cast<char*>(buffer);
		document.Load(data, size);
	} catch (PoDoFo::PdfError& e) {
		return false;
	}

	return true;
}

//------------------------------------------------------------------------------
bool PdfMetadataFilter::SupportsInMemoryProcessing() const
{
	return true;
}

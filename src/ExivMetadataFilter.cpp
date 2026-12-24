#include "ExivMetadataFilter.hpp"

#include <exiv2/exiv2.hpp>

#include <cerrno>
#include <cstdlib>
#include <cstdint>
#include <cstring>
#include <exception>
#include <limits>
#include <string>

#include <fcntl.h>
#include <sys/mman.h>
#include <sys/stat.h>
#include <unistd.h>

#include "Log.hpp"

using namespace ExifAdapter;

namespace {

class MappedInput {
public:
	MappedInput(const std::string& path, std::string& error)
		: fd(::open(path.c_str(), O_RDONLY)), mapping(MAP_FAILED), size(0) {
		if (fd == -1) {
			error = std::string("Failed to open image file: ") + std::strerror(errno);
			return;
		}

		struct stat statbuf;
		if (::fstat(fd, &statbuf) == -1) {
			const int system_error = errno;
			::close(fd);
			fd = -1;
			error = std::string("Failed to stat image file: ") + std::strerror(system_error);
			return;
		}

		if (statbuf.st_size <= 0 ||
			static_cast<std::uintmax_t>(statbuf.st_size) >
				static_cast<std::uintmax_t>(std::numeric_limits<std::size_t>::max()) ||
			statbuf.st_size > std::numeric_limits<long>::max()) {
			::close(fd);
			fd = -1;
			error = "Invalid image file size";
			return;
		}

		size = static_cast<std::size_t>(statbuf.st_size);
		mapping = ::mmap(nullptr, size, PROT_READ, MAP_PRIVATE, fd, 0);
		if (mapping == MAP_FAILED) {
			const int system_error = errno;
			::close(fd);
			fd = -1;
			error = std::string("Failed to map image file: ") + std::strerror(system_error);
		}
	}

	~MappedInput() { Close(); }

	bool IsValid() const { return mapping != MAP_FAILED; }
	const Exiv2::byte* Data() const { return static_cast<const Exiv2::byte*>(mapping); }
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

class MappedOutput {
public:
	MappedOutput(const std::string& path, std::string& error)
		: filename(path + ".exiv-XXXXXX"), fd(::mkstemp(&filename[0])) {
		if (fd == -1)
			error = std::string("Failed to create image output: ") + std::strerror(errno);
	}

	~MappedOutput() {
		if (fd != -1) ::close(fd);
		if (!filename.empty()) ::unlink(filename.c_str());
	}

	bool IsValid() const { return fd != -1; }

	bool Write(const Exiv2::byte* data, std::size_t size, std::string& error)
	{
		if (size == 0 || static_cast<std::uintmax_t>(size) >
			static_cast<std::uintmax_t>(std::numeric_limits<off_t>::max())) {
			error = "Invalid image output size";
			return false;
		}

		if (::ftruncate(fd, static_cast<off_t>(size)) == -1) {
			error = std::string("Failed to size image output: ") + std::strerror(errno);
			return false;
		}

		void* mapping = ::mmap(nullptr, size, PROT_READ | PROT_WRITE, MAP_SHARED, fd, 0);
		if (mapping == MAP_FAILED) {
			error = std::string("Failed to map image output: ") + std::strerror(errno);
			return false;
		}

		std::memcpy(mapping, data, size);
		const int sync_result = ::msync(mapping, size, MS_SYNC);
		const int sync_error = errno;
		const int unmap_result = ::munmap(mapping, size);
		const int unmap_error = errno;
		if (sync_result == -1) {
			error = std::string("Failed to sync image output: ") + std::strerror(sync_error);
			return false;
		}
		if (unmap_result == -1) {
			error = std::string("Failed to unmap image output: ") + std::strerror(unmap_error);
			return false;
		}
		return true;
	}

	bool Commit(const std::string& path, std::string& error)
	{
		const int close_result = ::close(fd);
		const int close_error = errno;
		fd = -1;
		if (close_result == -1) {
			error = std::string("Failed to close image output: ") + std::strerror(close_error);
			return false;
		}

		if (::rename(filename.c_str(), path.c_str()) == -1) {
			error = std::string("Failed to commit image output: ") + std::strerror(errno);
			return false;
		}

		filename.clear();
		return true;
	}

private:
	std::string filename;
	int fd;
};

}

//------------------------------------------------------------------------------
ExivMetadataFilter::ExivMetadataFilter() {
	// http://dev.exiv2.org/projects/exiv2/wiki/Supported_image_formats
	mime_types.push_back("image/jpeg");
	mime_types.push_back("image/x-exv");
	mime_types.push_back("image/x-canon-cr2");
	mime_types.push_back("image/x-canon-crw");
	mime_types.push_back("image/tiff");
	mime_types.push_back("image/x-nikon-nef");
	mime_types.push_back("image/x-pentax-pef");
	mime_types.push_back("image/x-samsung-srw");
	mime_types.push_back("image/x-olympus-orf");
	mime_types.push_back("image/png");
	mime_types.push_back("image/pgf");
	mime_types.push_back("application/rdf+xml");
	mime_types.push_back("image/x-photoshop");
	mime_types.push_back("image/jp2");
}

//------------------------------------------------------------------------------
ExivMetadataFilter::~ExivMetadataFilter() {}

//------------------------------------------------------------------------------
bool ExivMetadataFilter::ProcessFile(const std::string& path, std::string& error)
{
	try {
		MappedInput input(path, error);
		if (!input.IsValid()) return false;

		MappedOutput output(path, error);
		if (!output.IsValid()) return false;

		// MemIo keeps the mapped input until metadata changes require a private copy.
		Exiv2::Image::AutoPtr image = Exiv2::ImageFactory::open(
			input.Data(), static_cast<long>(input.Size()));
		if (image.get() == nullptr) {
			error = "Unsupported image format";
			return false;
		}
		image->readMetadata();
		image->clearMetadata();
		image->writeMetadata();

		Exiv2::BasicIo& io = image->io();
		const Exiv2::byte* data = io.mmap();
		const std::size_t size = io.size();
		const bool written = output.Write(data, size, error);
		const int unmap_result = io.munmap();
		if (!written) return false;
		if (unmap_result != 0) {
			error = "Failed to unmap processed image data";
			return false;
		}

		image.reset();
		input.Close();
		return output.Commit(path, error);
	} catch (const Exiv2::AnyError& exception) {
		error = exception.what();
	} catch (const std::exception& exception) {
		error = exception.what();
	} catch (...) {
		error = "unknown Exiv2 error while processing image file";
	}
	return false;
}

//------------------------------------------------------------------------------
bool ExivMetadataFilter::ProcessMemory(std::uint8_t** buffer, libecap::size_type* size, std::string& error)
{
	try {
		if (!buffer || !*buffer || !size || *size == 0) {
			error = "Invalid image buffer";
			return false;
		}
		if (*size > static_cast<libecap::size_type>(
				std::numeric_limits<long>::max())) {
			error = "Image buffer is too large";
			return false;
		}

		Exiv2::Image::AutoPtr image = Exiv2::ImageFactory::open(
			*buffer, static_cast<long>(*size));
		if (image.get() == nullptr) {
			error = "Unsupported image format";
			return false;
		}
		image->readMetadata();
		image->clearMetadata();
		image->writeMetadata();

		Exiv2::BasicIo& io = image->io();
		const Exiv2::byte* data = io.mmap();
		const std::size_t output_size = io.size();
		if (static_cast<std::uintmax_t>(output_size) >
			static_cast<std::uintmax_t>(std::numeric_limits<libecap::size_type>::max())) {
			io.munmap();
			error = "Processed image is too large";
			return false;
		}

		std::uint8_t* new_buffer = *buffer;
		if (static_cast<std::size_t>(*size) < output_size) {
			new_buffer = static_cast<std::uint8_t*>(std::realloc(*buffer, output_size));
			if (!new_buffer) {
				io.munmap();
				error = "Failed to allocate memory";
				return false;
			}
		}

		std::memcpy(new_buffer, data, output_size);
		const int unmap_result = io.munmap();
		if (unmap_result != 0) {
			if (new_buffer != *buffer) *buffer = new_buffer;
			error = "Failed to unmap processed image data";
			return false;
		}

		*buffer = new_buffer;
		*size = static_cast<libecap::size_type>(output_size);
		return true;
	} catch (const Exiv2::AnyError& exception) {
		error = exception.what();
	} catch (const std::exception& exception) {
		error = exception.what();
	} catch (...) {
		error = "unknown Exiv2 error while processing image buffer";
	}
	return false;
}

//------------------------------------------------------------------------------
bool ExivMetadataFilter::CanProcess(const std::string& path) const
{
	try {
		std::string error;
		MappedInput input(path, error);
		if (!input.IsValid()) return false;
		const int image_type = Exiv2::ImageFactory::getType(
			input.Data(), static_cast<long>(input.Size()));
		return IsImageTypeSupported(image_type);
	} catch (const Exiv2::AnyError&) {
		return false;
	} catch (const std::exception&) {
		return false;
	}
}

//------------------------------------------------------------------------------
bool ExivMetadataFilter::IsImageTypeSupported(int type) const
{
	if (type == Exiv2::ImageType::none) return false;

	std::string mime_type;

	switch (type) {
		case Exiv2::ImageType::jpeg:mime_type = "image/jpeg";
			break;
		case Exiv2::ImageType::exv:mime_type = "image/x-exv";
			break;
		case Exiv2::ImageType::cr2:mime_type = "image/x-canon-cr2";
			break;
		case Exiv2::ImageType::crw:mime_type = "image/x-canon-crw";
			break;
		case Exiv2::ImageType::tiff:mime_type = "image/tiff";
			break;
		case Exiv2::ImageType::orf:mime_type = "image/x-olympus-orf";
			break;
		case Exiv2::ImageType::png:mime_type = "image/png";
			break;
		case Exiv2::ImageType::pgf:mime_type = "image/pgf";
			break;
		case Exiv2::ImageType::xmp:mime_type = "application/rdf+xml";
			break;
		case Exiv2::ImageType::psd:mime_type = "image/x-photoshop";
			break;
		case Exiv2::ImageType::jp2:mime_type = "image/jp2";
			break;
		default:
			return false;
	}

	return IsMimeTypeSupported(mime_type);
}

//------------------------------------------------------------------------------
bool ExivMetadataFilter::CanProcess(std::uint8_t* buffer, libecap::size_type size) const
{
	if (size > static_cast<libecap::size_type>(std::numeric_limits<long>::max()))
		return false;

	const int type = Exiv2::ImageFactory::getType(buffer, static_cast<long>(size));
	return IsImageTypeSupported(type);
}

//------------------------------------------------------------------------------
bool ExivMetadataFilter::SupportsInMemoryProcessing() const
{
	return true;
}

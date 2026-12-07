#include "ExivMetadataFilter.hpp"

#include <exiv2/exiv2.hpp>

#include <cerrno>
#include <cstdlib>
#include <cstdint>
#include <cstring>
#include <limits>
#include <stdexcept>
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
	explicit MappedInput(const std::string& path)
		: fd(::open(path.c_str(), O_RDONLY)), mapping(MAP_FAILED), size(0) {
		if (fd == -1)
			throw MetadataFilter::Exception(
				std::string("Failed to open image file: ") + std::strerror(errno));

		struct stat statbuf;
		if (::fstat(fd, &statbuf) == -1) {
			const int error = errno;
			::close(fd);
			fd = -1;
			throw MetadataFilter::Exception(
				std::string("Failed to stat image file: ") + std::strerror(error));
		}

		if (statbuf.st_size <= 0 ||
			static_cast<std::uintmax_t>(statbuf.st_size) >
				static_cast<std::uintmax_t>(std::numeric_limits<std::size_t>::max()) ||
			statbuf.st_size > std::numeric_limits<long>::max()) {
			::close(fd);
			fd = -1;
			throw MetadataFilter::Exception("Invalid image file size");
		}

		size = static_cast<std::size_t>(statbuf.st_size);
		mapping = ::mmap(nullptr, size, PROT_READ, MAP_PRIVATE, fd, 0);
		if (mapping == MAP_FAILED) {
			const int error = errno;
			::close(fd);
			fd = -1;
			throw MetadataFilter::Exception(
				std::string("Failed to map image file: ") + std::strerror(error));
		}
	}

	~MappedInput() {
		Close();
	}

	const Exiv2::byte* Data() const
	{
		return static_cast<const Exiv2::byte*>(mapping);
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

class MappedOutput {
public:
	explicit MappedOutput(const std::string& path)
		: filename(path + ".exiv-XXXXXX"), fd(-1) {
		fd = ::mkstemp(&filename[0]);
		if (fd == -1)
			throw MetadataFilter::Exception(
				std::string("Failed to create image output: ") + std::strerror(errno));
	}

	~MappedOutput()	{
		if (fd != -1)
			::close(fd);
		if (!filename.empty())
			::unlink(filename.c_str());
	}

	void Write(const Exiv2::byte* data, std::size_t size)
	{
		if (size == 0 || static_cast<std::uintmax_t>(size) >
			static_cast<std::uintmax_t>(std::numeric_limits<off_t>::max()))
			throw MetadataFilter::Exception("Invalid image output size");

		if (::ftruncate(fd, static_cast<off_t>(size)) == -1)
			throw MetadataFilter::Exception(
				std::string("Failed to size image output: ") + std::strerror(errno));

		void* mapping = ::mmap(nullptr, size,
			PROT_READ | PROT_WRITE, MAP_SHARED, fd, 0);
		if (mapping == MAP_FAILED)
			throw MetadataFilter::Exception(
				std::string("Failed to map image output: ") + std::strerror(errno));

		std::memcpy(mapping, data, size);
		const int sync_result = ::msync(mapping, size, MS_SYNC);
		const int sync_error = errno;
		const int unmap_result = ::munmap(mapping, size);
		const int unmap_error = errno;
		if (sync_result == -1)
			throw MetadataFilter::Exception(
				std::string("Failed to sync image output: ") + std::strerror(sync_error));
		if (unmap_result == -1)
			throw MetadataFilter::Exception(
				std::string("Failed to unmap image output: ") + std::strerror(unmap_error));
	}

	void Commit(const std::string& path)
	{
		const int close_result = ::close(fd);
		const int close_error = errno;
		fd = -1;
		if (close_result == -1)
			throw MetadataFilter::Exception(
				std::string("Failed to close image output: ") + std::strerror(close_error));

		if (::rename(filename.c_str(), path.c_str()) == -1)
			throw MetadataFilter::Exception(
				std::string("Failed to commit image output: ") + std::strerror(errno));

		filename.clear();
	}

private:
	std::string filename;
	int fd;
};

}

//------------------------------------------------------------------------------
ExivMetadataFilter::ExivMetadataFilter()
{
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
ExivMetadataFilter::~ExivMetadataFilter()
{
}

//------------------------------------------------------------------------------
void ExivMetadataFilter::ProcessFile(const std::string& path)
{
	try {
		MappedInput input(path);
		MappedOutput output(path);
		// MemIo keeps the mapped input until metadata changes require a private copy.
		Exiv2::Image::AutoPtr image = Exiv2::ImageFactory::open(
			input.Data(), static_cast<long>(input.Size()));
		if (image.get() == nullptr)
			throw MetadataFilter::Exception("Unsupported image format");
		image->readMetadata();
		image->clearMetadata();
		image->writeMetadata();

		Exiv2::BasicIo& io = image->io();
		const Exiv2::byte* data = io.mmap();
		const std::size_t size = io.size();
		output.Write(data, size);
		if (io.munmap() != 0)
			throw MetadataFilter::Exception("Failed to unmap processed image data");

		image.reset();
		input.Close();
		output.Commit(path);
	} catch (const MetadataFilter::Exception&) {
		throw;
	} catch (const Exiv2::AnyError& error) {
		throw MetadataFilter::Exception(error.what());
	} catch (const std::exception& error) {
		throw MetadataFilter::Exception(error.what());
	}
}

//------------------------------------------------------------------------------
void ExivMetadataFilter::ProcessMemory(std::uint8_t** buffer, libecap::size_type* size)
{
	try {
		if (*size > static_cast<libecap::size_type>(
				std::numeric_limits<long>::max()))
			throw std::runtime_error("Image buffer is too large");

		Exiv2::Image::AutoPtr image = Exiv2::ImageFactory::open(
			*buffer, static_cast<long>(*size));
		if (image.get() == nullptr)
			throw MetadataFilter::Exception("Unsupported image format");
		image->readMetadata();
		image->clearMetadata();
		image->writeMetadata();

		Exiv2::BasicIo& io = image->io();
		const Exiv2::byte* data = io.mmap();
		const std::size_t output_size = io.size();
		if (static_cast<std::uintmax_t>(output_size) >
			static_cast<std::uintmax_t>(std::numeric_limits<libecap::size_type>::max()))
			throw std::runtime_error("Processed image is too large");
		if (static_cast<std::size_t>(*size) < output_size) {
			std::uint8_t* new_buffer = static_cast<std::uint8_t*>(
				std::realloc(*buffer, output_size));
			if (!new_buffer)
				throw std::runtime_error("Failed to allocate memory");
			*buffer = new_buffer;
		}
		*size = static_cast<libecap::size_type>(output_size);
		std::memcpy(*buffer, data, output_size);
		if (io.munmap() != 0)
			throw MetadataFilter::Exception("Failed to unmap processed image data");
	} catch (const Exiv2::AnyError& error) {
		throw MetadataFilter::Exception(error.what());
	} catch (const MetadataFilter::Exception&) {
		throw;
	} catch (const std::exception& error) {
		throw MetadataFilter::Exception(error.what());
	}
}

//------------------------------------------------------------------------------
bool ExivMetadataFilter::CanProcess(const std::string& path) const
{
	try {
		MappedInput input(path);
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

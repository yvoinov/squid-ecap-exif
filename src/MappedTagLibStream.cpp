#include "MappedTagLibStream.hpp"

#include <algorithm>
#include <cerrno>
#include <cstdint>
#include <cstring>
#include <limits>
#include <stdexcept>

#include <fcntl.h>
#include <sys/mman.h>
#include <sys/stat.h>
#include <unistd.h>

using namespace ExifAdapter;

//------------------------------------------------------------------------------
MappedTagLibStream::MappedTagLibStream(
	const std::string& path, bool read_only)
	: path(path), fd(-1), read_only(read_only), mapping(MAP_FAILED),
	  size(0), position(0) {
	fd = ::open(path.c_str(), read_only ? O_RDONLY : O_RDWR);
	if (fd == -1)
		throw std::runtime_error(
			std::string("Failed to open mapped TagLib stream: ") +
			std::strerror(errno));

	struct stat statbuf;
	if (::fstat(fd, &statbuf) == -1) {
		const int error = errno;
		::close(fd);
		fd = -1;
		throw std::runtime_error(
			std::string("Failed to stat mapped TagLib stream: ") +
			std::strerror(error));
	}

	if (statbuf.st_size < 0 ||
		static_cast<std::uintmax_t>(statbuf.st_size) >
			static_cast<std::uintmax_t>(std::numeric_limits<std::size_t>::max())) {
		::close(fd);
		fd = -1;
		throw std::runtime_error("Mapped TagLib stream is too large");
	}

	size = static_cast<std::size_t>(statbuf.st_size);
	try {
		Map();
	} catch (...) {
		::close(fd);
		fd = -1;
		throw;
	}
}

//------------------------------------------------------------------------------
MappedTagLibStream::~MappedTagLibStream() {
	Unmap();
	if (fd != -1)
		::close(fd);
}

//------------------------------------------------------------------------------
TagLib::FileName MappedTagLibStream::name() const
{
	return path.c_str();
}

//------------------------------------------------------------------------------
TagLib::ByteVector MappedTagLibStream::readBlock(std::size_t length)
{
	const std::size_t available = position < size ? size - position : 0;
	const std::size_t bytes_to_read = std::min(std::min(length, available),
		static_cast<std::size_t>(std::numeric_limits<unsigned int>::max()));
	if (bytes_to_read == 0)
		return TagLib::ByteVector();

	TagLib::ByteVector result(
		static_cast<const char*>(mapping) + position,
		static_cast<unsigned int>(bytes_to_read));
	position += bytes_to_read;
	return result;
}

//------------------------------------------------------------------------------
void MappedTagLibStream::writeBlock(const TagLib::ByteVector& data)
{
	if (read_only)
		throw std::runtime_error("Mapped TagLib stream is read-only");

	if (data.size() > std::numeric_limits<std::size_t>::max() - position)
		throw std::runtime_error("Mapped TagLib stream size overflow");

	const std::size_t end = position + data.size();
	if (end > size)
		Resize(end);

	if (!data.isEmpty())
		std::memcpy(static_cast<char*>(mapping) + position,
			data.data(), data.size());
	position = end;
}

//------------------------------------------------------------------------------
void MappedTagLibStream::insert(const TagLib::ByteVector& data,
	unsigned long start, unsigned long replace)
{
	if (static_cast<std::uintmax_t>(start) >
		static_cast<std::uintmax_t>(std::numeric_limits<std::size_t>::max()) ||
		static_cast<std::uintmax_t>(replace) >
		static_cast<std::uintmax_t>(std::numeric_limits<std::size_t>::max()))
		throw std::runtime_error("Invalid TagLib insertion range");
	Insert(data.data(), data.size(), static_cast<std::size_t>(start),
		static_cast<std::size_t>(replace));
}

//------------------------------------------------------------------------------
void MappedTagLibStream::removeBlock(unsigned long start, unsigned long length)
{
	if (static_cast<std::uintmax_t>(start) >
		static_cast<std::uintmax_t>(std::numeric_limits<std::size_t>::max()) ||
		static_cast<std::uintmax_t>(length) >
		static_cast<std::uintmax_t>(std::numeric_limits<std::size_t>::max()))
		throw std::runtime_error("Invalid TagLib removal range");
	Insert(nullptr, 0, static_cast<std::size_t>(start),
		static_cast<std::size_t>(length));
}

//------------------------------------------------------------------------------
bool MappedTagLibStream::readOnly() const
{
	return read_only;
}

//------------------------------------------------------------------------------
bool MappedTagLibStream::isOpen() const
{
	return fd != -1;
}

//------------------------------------------------------------------------------
void MappedTagLibStream::seek(long offset, Position origin)
{
	long base = 0;
	if (origin == Current) {
		if (static_cast<std::uintmax_t>(position) >
			static_cast<std::uintmax_t>(std::numeric_limits<long>::max()))
			throw std::runtime_error("Invalid TagLib seek position");
		base = static_cast<long>(position);
	} else if (origin == End) {
		if (static_cast<std::uintmax_t>(size) >
			static_cast<std::uintmax_t>(std::numeric_limits<long>::max()))
			throw std::runtime_error("Invalid TagLib seek position");
		base = static_cast<long>(size);
	}

	if (offset < -base ||
		(offset > 0 && base > std::numeric_limits<long>::max() - offset))
		throw std::runtime_error("Invalid TagLib seek offset");

	const long target = base + offset;
	if (target < 0 || static_cast<std::uintmax_t>(target) >
		static_cast<std::uintmax_t>(std::numeric_limits<std::size_t>::max()))
		throw std::runtime_error("Invalid TagLib seek offset");
	position = static_cast<std::size_t>(target);
}

//------------------------------------------------------------------------------
// There are no stream status flags to reset; the read position must remain unchanged.
void MappedTagLibStream::clear()
{
}

//------------------------------------------------------------------------------
void MappedTagLibStream::Flush()
{
	if (mapping != MAP_FAILED && size != 0 &&
		::msync(mapping, size, MS_SYNC) == -1)
		throw std::runtime_error(
			std::string("Failed to sync TagLib stream: ") +
			std::strerror(errno));
}

//------------------------------------------------------------------------------
long MappedTagLibStream::tell() const
{
	if (static_cast<std::uintmax_t>(position) >
			static_cast<std::uintmax_t>(std::numeric_limits<long>::max()))
		throw std::runtime_error("TagLib stream position exceeds long range");
	return static_cast<long>(position);
}

//------------------------------------------------------------------------------
long MappedTagLibStream::length()
{
	if (static_cast<std::uintmax_t>(size) >
			static_cast<std::uintmax_t>(std::numeric_limits<long>::max()))
		throw std::runtime_error("TagLib stream length exceeds long range");
	return static_cast<long>(size);
}

//------------------------------------------------------------------------------
void MappedTagLibStream::truncate(long length)
{
	if (read_only || length < 0 ||
		static_cast<std::uintmax_t>(length) >
			static_cast<std::uintmax_t>(std::numeric_limits<std::size_t>::max()))
		throw std::runtime_error("Invalid mapped TagLib stream length");

	Resize(static_cast<std::size_t>(length));
	if (position > size)
		position = size;
}

//------------------------------------------------------------------------------
void MappedTagLibStream::Map()
{
	if (size == 0)
		return;

	mapping = ::mmap(nullptr, size,
		read_only ? PROT_READ : PROT_READ | PROT_WRITE,
		read_only ? MAP_PRIVATE : MAP_SHARED, fd, 0);
	if (mapping == MAP_FAILED)
		throw std::runtime_error(
			std::string("Failed to map TagLib stream: ") +
			std::strerror(errno));
}

//------------------------------------------------------------------------------
void MappedTagLibStream::Unmap()
{
	if (mapping != MAP_FAILED) {
		::munmap(mapping, size);
		mapping = MAP_FAILED;
	}
}

//------------------------------------------------------------------------------
// TagLib inserts and removes variable-length tags, so each size change needs a new mapping.
void MappedTagLibStream::Resize(std::size_t new_size)
{
	if (new_size == size)
		return;

	if (static_cast<std::uintmax_t>(new_size) >
		static_cast<std::uintmax_t>(std::numeric_limits<off_t>::max()))
		throw std::runtime_error("Mapped TagLib stream exceeds file offset range");

	Flush();
	Unmap();
	if (::ftruncate(fd, static_cast<off_t>(new_size)) == -1) {
		const int error = errno;
		Map();
		throw std::runtime_error(
			std::string("Failed to resize TagLib stream: ") +
			std::strerror(error));
	}

	size = new_size;
	Map();
}

//------------------------------------------------------------------------------
void MappedTagLibStream::Insert(const char* data, std::size_t data_size,
	std::size_t start, std::size_t replace)
{
	if (read_only || start > size || replace > size - start)
		throw std::runtime_error("Invalid TagLib stream insertion range");

	const std::size_t tail_size = size - start - replace;
	if (data_size > std::numeric_limits<std::size_t>::max() - (size - replace))
		throw std::runtime_error("TagLib stream size overflow");

	const std::size_t new_size = size - replace + data_size;
	if (new_size > size)
		Resize(new_size);

	char* bytes = static_cast<char*>(mapping);
	if (tail_size != 0)
		std::memmove(bytes + start + data_size,
			bytes + start + replace, tail_size);
	if (data_size != 0)
		std::memcpy(bytes + start, data, data_size);

	if (new_size < size)
		Resize(new_size);

	if (position > start)
		position = position >= start + replace ?
			position - replace + data_size : start + data_size;
}

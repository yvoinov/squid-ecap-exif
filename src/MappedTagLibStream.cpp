#include "MappedTagLibStream.hpp"

#include <algorithm>
#include <cerrno>
#include <cstdint>
#include <cstring>
#include <exception>
#include <limits>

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
	if (fd == -1) {
		SetError(std::string("Failed to open mapped TagLib stream: ") +
			std::strerror(errno));
		return;
	}

	struct stat statbuf;
	if (::fstat(fd, &statbuf) == -1) {
		const int system_error = errno;
		::close(fd);
		fd = -1;
		SetError(std::string("Failed to stat mapped TagLib stream: ") +
			std::strerror(system_error));
		return;
	}

	if (statbuf.st_size < 0 ||
		static_cast<std::uintmax_t>(statbuf.st_size) >
			static_cast<std::uintmax_t>(std::numeric_limits<std::size_t>::max())) {
		::close(fd);
		fd = -1;
		SetError("Mapped TagLib stream is too large");
		return;
	}

	size = static_cast<std::size_t>(statbuf.st_size);
	Map();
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
	if (mapping == MAP_FAILED && size != 0) return TagLib::ByteVector();

	const std::size_t available = position < size ? size - position : 0;
	const std::size_t bytes_to_read = std::min(std::min(length, available),
		static_cast<std::size_t>(std::numeric_limits<unsigned int>::max()));
	if (bytes_to_read == 0)
		return TagLib::ByteVector();

	try {
		TagLib::ByteVector result(
			static_cast<const char*>(mapping) + position,
			static_cast<unsigned int>(bytes_to_read));
		position += bytes_to_read;
		return result;
	} catch (const std::exception& exception) {
		SetError(exception.what());
	} catch (...) {
		SetError("Failed to read mapped TagLib stream");
	}
	return TagLib::ByteVector();
}

//------------------------------------------------------------------------------
void MappedTagLibStream::writeBlock(const TagLib::ByteVector& data)
{
	if (read_only) {
		SetError("Mapped TagLib stream is read-only");
		return;
	}

	if (data.size() > std::numeric_limits<std::size_t>::max() - position) {
		SetError("Mapped TagLib stream size overflow");
		return;
	}

	const std::size_t end = position + data.size();
	if (end > size && !Resize(end)) return;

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
		static_cast<std::uintmax_t>(std::numeric_limits<std::size_t>::max())) {
		SetError("Invalid TagLib insertion range");
		return;
	}
	Insert(data.data(), data.size(), static_cast<std::size_t>(start),
		static_cast<std::size_t>(replace));
}

//------------------------------------------------------------------------------
void MappedTagLibStream::removeBlock(unsigned long start, unsigned long length)
{
	if (static_cast<std::uintmax_t>(start) >
		static_cast<std::uintmax_t>(std::numeric_limits<std::size_t>::max()) ||
		static_cast<std::uintmax_t>(length) >
		static_cast<std::uintmax_t>(std::numeric_limits<std::size_t>::max())) {
		SetError("Invalid TagLib removal range");
		return;
	}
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
	return fd != -1 && error.empty();
}

//------------------------------------------------------------------------------
void MappedTagLibStream::seek(long offset, Position origin)
{
	long base = 0;
	if (origin == Current) {
		if (static_cast<std::uintmax_t>(position) >
			static_cast<std::uintmax_t>(std::numeric_limits<long>::max())) {
			SetError("Invalid TagLib seek position");
			return;
		}
		base = static_cast<long>(position);
	} else if (origin == End) {
		if (static_cast<std::uintmax_t>(size) >
			static_cast<std::uintmax_t>(std::numeric_limits<long>::max())) {
			SetError("Invalid TagLib seek position");
			return;
		}
		base = static_cast<long>(size);
	}

	if (offset < -base ||
		(offset > 0 && base > std::numeric_limits<long>::max() - offset)) {
		SetError("Invalid TagLib seek offset");
		return;
	}

	const long target = base + offset;
	if (target < 0 || static_cast<std::uintmax_t>(target) >
		static_cast<std::uintmax_t>(std::numeric_limits<std::size_t>::max())) {
		SetError("Invalid TagLib seek offset");
		return;
	}
	position = static_cast<std::size_t>(target);
}

//------------------------------------------------------------------------------
void MappedTagLibStream::clear()
{
}

//------------------------------------------------------------------------------
bool MappedTagLibStream::Flush()
{
	if (mapping != MAP_FAILED && size != 0 &&
		::msync(mapping, size, MS_SYNC) == -1) {
		SetError(std::string("Failed to sync TagLib stream: ") +
			std::strerror(errno));
		return false;
	}
	return error.empty();
}

//------------------------------------------------------------------------------
long MappedTagLibStream::tell() const
{
	if (static_cast<std::uintmax_t>(position) >
		static_cast<std::uintmax_t>(std::numeric_limits<long>::max())) {
		SetError("TagLib stream position exceeds long range");
		return 0;
	}
	return static_cast<long>(position);
}

//------------------------------------------------------------------------------
long MappedTagLibStream::length()
{
	if (static_cast<std::uintmax_t>(size) >
		static_cast<std::uintmax_t>(std::numeric_limits<long>::max())) {
		SetError("TagLib stream length exceeds long range");
		return 0;
	}
	return static_cast<long>(size);
}

//------------------------------------------------------------------------------
void MappedTagLibStream::truncate(long length)
{
	if (read_only || length < 0 ||
		static_cast<std::uintmax_t>(length) >
			static_cast<std::uintmax_t>(std::numeric_limits<std::size_t>::max())) {
		SetError("Invalid mapped TagLib stream length");
		return;
	}

	if (Resize(static_cast<std::size_t>(length)) && position > size)
		position = size;
}

//------------------------------------------------------------------------------
bool MappedTagLibStream::Map()
{
	if (size == 0) return true;

	mapping = ::mmap(nullptr, size,
		read_only ? PROT_READ : PROT_READ | PROT_WRITE,
		read_only ? MAP_PRIVATE : MAP_SHARED, fd, 0);
	if (mapping == MAP_FAILED) {
		SetError(std::string("Failed to map TagLib stream: ") +
			std::strerror(errno));
		return false;
	}
	return true;
}

//------------------------------------------------------------------------------
void MappedTagLibStream::Unmap()
{
	if (mapping != MAP_FAILED) {
		if (::munmap(mapping, size) == -1)
			SetError(std::string("Failed to unmap TagLib stream: ") +
				std::strerror(errno));
		mapping = MAP_FAILED;
	}
}

//------------------------------------------------------------------------------
// TagLib inserts and removes variable-length tags, so each size change needs a new mapping.
bool MappedTagLibStream::Resize(std::size_t new_size)
{
	if (new_size == size) return true;

	if (static_cast<std::uintmax_t>(new_size) >
		static_cast<std::uintmax_t>(std::numeric_limits<off_t>::max())) {
		SetError("Mapped TagLib stream exceeds file offset range");
		return false;
	}

	if (!Flush()) return false;
	Unmap();
	if (!error.empty()) return false;
	if (::ftruncate(fd, static_cast<off_t>(new_size)) == -1) {
		const int system_error = errno;
		Map();
		SetError(std::string("Failed to resize TagLib stream: ") +
			std::strerror(system_error));
		return false;
	}

	size = new_size;
	return Map();
}

//------------------------------------------------------------------------------
bool MappedTagLibStream::Insert(const char* data, std::size_t data_size,
	std::size_t start, std::size_t replace)
{
	if (read_only || start > size || replace > size - start) {
		SetError("Invalid TagLib stream insertion range");
		return false;
	}

	const std::size_t tail_size = size - start - replace;
	if (data_size > std::numeric_limits<std::size_t>::max() - (size - replace)) {
		SetError("TagLib stream size overflow");
		return false;
	}

	const std::size_t new_size = size - replace + data_size;
	if (new_size > size && !Resize(new_size)) return false;

	char* bytes = static_cast<char*>(mapping);
	if (tail_size != 0)
		std::memmove(bytes + start + data_size,
			bytes + start + replace, tail_size);
	if (data_size != 0)
		std::memcpy(bytes + start, data, data_size);

	if (new_size < size && !Resize(new_size)) return false;

	if (position > start)
		position = position >= start + replace ?
			position - replace + data_size : start + data_size;
	return true;
}

//------------------------------------------------------------------------------
void MappedTagLibStream::SetError(const std::string& message) const
{
	if (error.empty()) error = message;
}

//------------------------------------------------------------------------------
bool MappedTagLibStream::HasError(std::string& error_message) const
{
	if (error.empty()) return false;
	error_message = error;
	return true;
}

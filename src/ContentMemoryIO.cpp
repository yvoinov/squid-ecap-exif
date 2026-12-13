#include "ContentMemoryIO.hpp"

#include <cstdlib>
#include <cstring>
#include <algorithm>
#include <limits>
#include <stdexcept>

#include <libecap/common/errors.h>

#include "MemoryAreaDetails.hpp"

using namespace ExifAdapter;

//------------------------------------------------------------------------------
ContentMemoryIO::ContentMemoryIO(libecap::size_type expected_size)
	: buffer(nullptr), size(expected_size), offset(0), written(0) {
	if (expected_size == 0) return;

	buffer = static_cast<std::uint8_t*>(std::malloc(expected_size));
	if (!buffer) throw libecap::TextException("Failed to allocate memory");
	std::memset(buffer, 0, expected_size);
}

//------------------------------------------------------------------------------
ContentMemoryIO::~ContentMemoryIO() {
	std::free(buffer);
}

//------------------------------------------------------------------------------
libecap::size_type ContentMemoryIO::Write(const libecap::Area& data)
{
	if (data.size == 0) return 0;

	const libecap::size_type max_size =
		std::numeric_limits<libecap::size_type>::max();
	if (data.size > max_size - offset || data.size > max_size - written)
		throw libecap::TextException("Invalid buffer size");

	const libecap::size_type new_size = data.size + offset;
	if (new_size > size) {
		std::uint8_t* new_buffer = static_cast<std::uint8_t*>(
			std::realloc(buffer, new_size));
		if (!new_buffer) throw libecap::TextException("Failed to allocate memory");
		buffer = new_buffer;
		size = new_size;
	}

	std::memcpy(buffer + offset, data.start, data.size);
	offset += data.size;
	written += data.size;

	return data.size;
}

//------------------------------------------------------------------------------
void ContentMemoryIO::Shift(libecap::size_type bytes)
{
	offset += bytes;
}

//------------------------------------------------------------------------------
void ContentMemoryIO::ResetOffset()
{
	offset = 0;
}

//------------------------------------------------------------------------------
libecap::Area ContentMemoryIO::Read(libecap::size_type offset, libecap::size_type size)
{
	if (offset > std::numeric_limits<libecap::size_type>::max() - this->offset)
		return libecap::Area();

	const libecap::size_type position = this->offset + offset;
	if (position > this->written) return libecap::Area();

	libecap::size_type correct_size = std::min(size, this->written - position);

	if (correct_size == 0) return libecap::Area();

	libecap::shared_ptr<MemoryAreaDetails> details(new MemoryAreaDetails(correct_size));
	std::memcpy(details->GetAreaStart(), this->buffer + position, correct_size);
	return libecap::Area(details->GetAreaStart(), correct_size, details);
}

//------------------------------------------------------------------------------
void ContentMemoryIO::ApplyFilter(const libecap::shared_ptr<MetadataFilter>& filter)
{
	if (!filter || written == 0) return;

	if (!filter->CanProcessMemoryThreadSafe(buffer, written))
		return;

	libecap::size_type size = this->written;
	filter->ProcessMemoryThreadSafe(&buffer, &size);
	this->written = size;
}

//------------------------------------------------------------------------------
std::uint64_t ContentMemoryIO::GetLength() const
{
	return written;
}

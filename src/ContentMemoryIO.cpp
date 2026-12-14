#include "ContentMemoryIO.hpp"

#include <algorithm>
#include <cstring>
#include <limits>

#include <libecap/common/errors.h>

#include "MemoryAreaDetails.hpp"

using namespace ExifAdapter;

//------------------------------------------------------------------------------
ContentMemoryIO::ContentMemoryIO(libecap::size_type expected_size)
	: area_details(new MemoryAreaDetails(expected_size)),
	  size(expected_size), offset(0), written(0) {}

//------------------------------------------------------------------------------
ContentMemoryIO::~ContentMemoryIO() {}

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
		std::uint8_t* new_buffer = area_details->Reallocate(new_size);
		if (!new_buffer) throw libecap::TextException("Failed to allocate memory");
		size = new_size;
	}

	std::memcpy(area_details->GetAreaStart() + offset, data.start, data.size);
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

	return libecap::Area(
		reinterpret_cast<const char*>(area_details->GetAreaStart() + position),
		correct_size, area_details);
}

//------------------------------------------------------------------------------
void ContentMemoryIO::ApplyFilter(const libecap::shared_ptr<MetadataFilter>& filter)
{
	if (!filter || written == 0) return;

	if (!filter->CanProcessMemoryThreadSafe(area_details->GetAreaStart(), written))
		return;

	libecap::size_type size = this->written;
	filter->ProcessMemoryThreadSafe(area_details->GetAreaStartPtr(), &size);
	this->written = size;
}

//------------------------------------------------------------------------------
std::uint64_t ContentMemoryIO::GetLength() const
{
	return written;
}

#include "MemoryAreaDetails.hpp"

#include <cstdlib>

#include <libecap/common/errors.h>

using namespace ExifAdapter;

//------------------------------------------------------------------------------
MemoryAreaDetails::MemoryAreaDetails(libecap::size_type size) : start(nullptr) {
	if (size) {
		start = static_cast<std::uint8_t*>(std::malloc(size));
		if (!start)
			throw libecap::TextException("Failed to allocate memory");
	}
}

//------------------------------------------------------------------------------
MemoryAreaDetails::~MemoryAreaDetails() {
	std::free(start);
}

//------------------------------------------------------------------------------
std::uint8_t* MemoryAreaDetails::GetAreaStart() const
{
	return start;
}

//------------------------------------------------------------------------------
std::uint8_t** MemoryAreaDetails::GetAreaStartPtr()
{
	return &start;
}

//------------------------------------------------------------------------------
std::uint8_t* MemoryAreaDetails::Reallocate(libecap::size_type size)
{
	std::uint8_t* new_start = static_cast<std::uint8_t*>(std::realloc(start, size));
	if (new_start) start = new_start;
	return new_start;
}

#ifndef EXIF_ADAPTER_MEMORY_AREA_DETAILS_HPP
#define EXIF_ADAPTER_MEMORY_AREA_DETAILS_HPP

#include <cstdint>

#include <libecap/common/area.h>

namespace ExifAdapter {

class MemoryAreaDetails : public libecap::AreaDetails {
public:
	explicit MemoryAreaDetails(libecap::size_type size);
	~MemoryAreaDetails();

	std::uint8_t* GetAreaStart() const;
	std::uint8_t** GetAreaStartPtr();
	std::uint8_t* Reallocate(libecap::size_type size);

private:
	std::uint8_t* start;
};

}

#endif

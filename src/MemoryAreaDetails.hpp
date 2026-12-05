#ifndef __MEMORY_AREA_DETAILS_HPP__
#define __MEMORY_AREA_DETAILS_HPP__

#include <libecap/common/area.h>

namespace ExifAdapter {

class MemoryAreaDetails : public libecap::AreaDetails {
public:
	explicit MemoryAreaDetails(libecap::size_type size);
	~MemoryAreaDetails();

	char* GetAreaStart();

private:
	char* start;
};

}

#endif

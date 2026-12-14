#ifndef EXIF_ADAPTER_CONTENT_IO_FACTORY_HPP
#define EXIF_ADAPTER_CONTENT_IO_FACTORY_HPP

#include <cstdint>

#include <libecap/common/memory.h>

#include "ContentIO.hpp"

namespace ExifAdapter {

class ContentIOFactory {
public:
	static libecap::shared_ptr<ContentIO> CreateContentIO(
		const std::string& content_type);
	static libecap::shared_ptr<ContentIO> CreateContentIO(
		const std::string& content_type,
		std::uint64_t content_length,
		bool can_be_stored_in_memory);
	// content_length controls the storage policy; expected_size controls preallocation.
	static libecap::shared_ptr<ContentIO> CreateContentIO(
		const std::string& content_type,
		std::uint64_t content_length,
		bool can_be_stored_in_memory,
		libecap::size_type expected_size);
};

}

#endif

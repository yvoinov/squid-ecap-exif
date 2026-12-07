#include "Mp4MetadataFilter.hpp"

#include <array>
#include <cerrno>
#include <cstring>
#include <fcntl.h>
#include <limits>
#include <sys/mman.h>
#include <sys/stat.h>
#include <unistd.h>

namespace {

struct Atom {
	std::size_t size;
	std::size_t header_size;
	const std::uint8_t* type;
};

std::uint32_t ReadBE32(const std::uint8_t* data)
{
	return (static_cast<std::uint32_t>(data[0]) << 24) |
		(static_cast<std::uint32_t>(data[1]) << 16) |
		(static_cast<std::uint32_t>(data[2]) << 8) |
		static_cast<std::uint32_t>(data[3]);
}

std::uint64_t ReadBE64(const std::uint8_t* data)
{
	return (static_cast<std::uint64_t>(ReadBE32(data)) << 32) |
		ReadBE32(data + 4);
}

bool IsType(const std::uint8_t* type, const char* name)
{
	return std::memcmp(type, name, 4) == 0;
}

bool ReadAtom(const std::uint8_t* data, std::size_t remaining, Atom& atom)
{
	if (remaining < 8)
		return false;

	const std::uint32_t size32 = ReadBE32(data);
	atom.header_size = 8;
	std::uint64_t size = size32;

	if (size32 == 1) {
		if (remaining < 16)
			return false;
		atom.header_size = 16;
		size = ReadBE64(data + 8);
	} else if (size32 == 0) {
		size = remaining;
	}

	if (IsType(data + 4, "uuid")) {
		if (remaining < atom.header_size + 16)
			return false;
		atom.header_size += 16;
	}

	if (size < atom.header_size || size > remaining ||
		size > std::numeric_limits<std::size_t>::max())
		return false;

	atom.size = static_cast<std::size_t>(size);
	atom.type = data + 4;
	return true;
}

bool IsAdobeXmpUuid(const std::uint8_t* data, const Atom& atom)
{
	static const std::array<std::uint8_t, 16> xmp_uuid = {{
		0xbe, 0x7a, 0xcf, 0xcb, 0x97, 0xa9, 0x42, 0xe8,
		0x9c, 0x71, 0x99, 0x94, 0x91, 0xe3, 0xaf, 0xac
	}};

	return IsType(atom.type, "uuid") &&
		atom.header_size >= 24 &&
		std::memcmp(data + atom.header_size - xmp_uuid.size(),
			xmp_uuid.data(), xmp_uuid.size()) == 0;
}

void ProcessMetadataFields(std::uint8_t* data, const Atom& atom, bool modify)
{
	if (IsType(atom.type, "mvhd") || IsType(atom.type, "tkhd") ||
		IsType(atom.type, "mdhd")) {
		if (atom.size < 20)
			throw ExifAdapter::MetadataFilter::Exception(
				"Invalid MP4 time header");

		const std::uint8_t version = data[8];
		std::size_t time_size = 0;
		if (version == 0)
			time_size = 8;
		else if (version == 1)
			time_size = 16;
		else
			return;

		if (atom.size < 12 + time_size)
			throw ExifAdapter::MetadataFilter::Exception(
				"Truncated MP4 time header");

		if (modify)
			std::memset(data + 12, 0, time_size);
	} else if (IsType(atom.type, "hdlr")) {
		if (atom.size < 32)
			throw ExifAdapter::MetadataFilter::Exception(
				"Invalid MP4 handler atom");

		if (modify && atom.size > 32)
			std::memset(data + 32, 0, atom.size - 32);
	}
}

bool IsContainer(const std::uint8_t* type)
{
	static const std::array<const char*, 13> c_types = {{
		"moov", "trak", "mdia", "minf", "stbl", "edts", "dinf",
		"mvex", "moof", "traf", "mfra", "tref", "wave"
	}};

	for (const char* type_name : c_types)
		if (IsType(type, type_name))
			return true;

	return false;
}

void ProcessAtoms(std::uint8_t* data, std::size_t size,
	bool modify, std::size_t depth = 0)
{
	if (depth > 32)
		throw ExifAdapter::MetadataFilter::Exception(
			"MP4 atom nesting is too deep");

	std::size_t position = 0;
	while (position < size) {
		Atom atom;
		if (!ReadAtom(data + position, size - position, atom))
			throw ExifAdapter::MetadataFilter::Exception(
				"Invalid MP4 atom structure");

		std::uint8_t* atom_data = data + position;
		const bool metadata = IsType(atom.type, "meta") ||
			IsType(atom.type, "udta") ||
			IsAdobeXmpUuid(atom_data, atom);

		if (metadata) {
			if (modify) {
				const std::size_t free_header_size =
					atom.header_size - (IsType(atom.type, "uuid") ? 16 : 0);
				std::memcpy(atom_data + 4, "free", 4);
				std::memset(atom_data + free_header_size, 0,
					atom.size - free_header_size);
			}
		} else {
			ProcessMetadataFields(atom_data, atom, modify);
			if (IsContainer(atom.type))
				ProcessAtoms(atom_data + atom.header_size,
					atom.size - atom.header_size, modify, depth + 1);
		}

		position += atom.size;
	}
}

bool IsValidBrand(const std::uint8_t* brand)
{
	for (std::size_t index = 0; index < 4; ++index)
		if (brand[index] < 0x20 || brand[index] > 0x7e)
			return false;

	return true;
}

bool IsFtypSupported(const std::uint8_t* data, std::size_t size)
{
	Atom atom;
	if (size < 8 || ReadBE32(data) == 0 ||
		!ReadAtom(data, size, atom) ||
		!IsType(atom.type, "ftyp") || atom.size < atom.header_size + 8)
		return false;

	const std::size_t brands_offset = atom.header_size;
	const std::size_t brands_size = atom.size - brands_offset;
	if (brands_size < 8 || (brands_size - 8) % 4 != 0)
		return false;

	if (!IsValidBrand(data + brands_offset))
		return false;

	for (std::size_t offset = 8; offset < brands_size; offset += 4)
		if (!IsValidBrand(data + brands_offset + offset))
			return false;

	return true;
}

} // namespace

using namespace ExifAdapter;

//------------------------------------------------------------------------------
Mp4MetadataFilter::Mp4MetadataFilter() {
	mime_types.push_back("audio/3gpp");
	mime_types.push_back("audio/3gpp2");
	mime_types.push_back("video/3gpp");
	mime_types.push_back("video/3gpp2");
	mime_types.push_back("audio/mp4");
	mime_types.push_back("audio/mp4a-latm");
	mime_types.push_back("audio/x-m4a");
	mime_types.push_back("video/mp4");
	mime_types.push_back("video/quicktime");
}

//------------------------------------------------------------------------------
Mp4MetadataFilter::~Mp4MetadataFilter() {}

//------------------------------------------------------------------------------
void Mp4MetadataFilter::ProcessFile(const std::string& path)
{
	const int fd = ::open(path.c_str(), O_RDWR);
	if (fd == -1)
		throw MetadataFilter::Exception(
			std::string("Failed to open MP4 file: ") + std::strerror(errno));

	struct stat statbuf;
	if (::fstat(fd, &statbuf) == -1) {
		const int error = errno;
		::close(fd);
		throw MetadataFilter::Exception(
			std::string("Failed to stat MP4 file: ") + std::strerror(error));
	}

	if (statbuf.st_size < 16 ||
		static_cast<std::uintmax_t>(statbuf.st_size) >
			static_cast<std::uintmax_t>(std::numeric_limits<std::size_t>::max())) {
		::close(fd);
		throw MetadataFilter::Exception("Invalid MP4 file size");
	}

	const std::size_t file_size = static_cast<std::size_t>(statbuf.st_size);
	void* mapping = ::mmap(nullptr, file_size,
		PROT_READ | PROT_WRITE, MAP_SHARED, fd, 0);
	const int map_error = errno;
	::close(fd);
	if (mapping == MAP_FAILED)
		throw MetadataFilter::Exception(
			std::string("Failed to map MP4 file: ") + std::strerror(map_error));

	try {
		std::uint8_t* data = static_cast<std::uint8_t*>(mapping);
		if (!IsFtypSupported(data, file_size))
			throw MetadataFilter::Exception("File format is not supported");

		// Validate the complete atom tree before changing any bytes.
		ProcessAtoms(data, file_size, false);
		ProcessAtoms(data, file_size, true);

		if (::msync(mapping, file_size, MS_SYNC) == -1)
			throw MetadataFilter::Exception(
				std::string("Failed to sync MP4 file: ") + std::strerror(errno));
	} catch (...) {
		::munmap(mapping, file_size);
		throw;
	}

	if (::munmap(mapping, file_size) == -1)
		throw MetadataFilter::Exception(
			std::string("Failed to unmap MP4 file: ") + std::strerror(errno));
}

//------------------------------------------------------------------------------
void Mp4MetadataFilter::ProcessMemory(std::uint8_t** buffer,
	libecap::size_type* size)
{
	if (!buffer || !*buffer || !size || *size < 16)
		throw MetadataFilter::Exception("Invalid MP4 buffer");

	std::uint8_t* data = *buffer;
	const std::size_t data_size = static_cast<std::size_t>(*size);
	if (!IsFtypSupported(data, data_size))
		throw MetadataFilter::Exception("File format is not supported");

	ProcessAtoms(data, data_size, false);
	ProcessAtoms(data, data_size, true);
}

//------------------------------------------------------------------------------
bool Mp4MetadataFilter::CanProcess(const std::string& path) const
{
	const int fd = ::open(path.c_str(), O_RDONLY);
	if (fd == -1)
		return false;

	struct stat statbuf;
	if (::fstat(fd, &statbuf) == -1 || statbuf.st_size < 16 ||
		static_cast<std::uintmax_t>(statbuf.st_size) >
			static_cast<std::uintmax_t>(std::numeric_limits<std::size_t>::max())) {
		::close(fd);
		return false;
	}

	const std::size_t file_size = static_cast<std::size_t>(statbuf.st_size);
	void* mapping = ::mmap(nullptr, file_size, PROT_READ, MAP_PRIVATE, fd, 0);
	::close(fd);
	if (mapping == MAP_FAILED)
		return false;

	const bool supported = IsFtypSupported(
		static_cast<const std::uint8_t*>(mapping), file_size);
	::munmap(mapping, file_size);
	return supported;
}

//------------------------------------------------------------------------------
bool Mp4MetadataFilter::CanProcess(std::uint8_t* buffer,
	libecap::size_type size) const
{
	return buffer && size >= 16 && IsFtypSupported(buffer,
		static_cast<std::size_t>(size));
}

//------------------------------------------------------------------------------
bool Mp4MetadataFilter::SupportsInMemoryProcessing() const
{
	return true;
}

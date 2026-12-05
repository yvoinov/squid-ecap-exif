#include "Mp4MetadataFilter.hpp"

#include <fstream>

#include <cerrno>
#include <fcntl.h>
#include <cstring>
#include <array>
#include <limits>
#include <sys/mman.h>
#include <sys/stat.h>
#include <unistd.h>

#include "Log.hpp"

static std::uint32_t ReadBE32(const std::uint8_t* p_data) {
	return (static_cast<std::uint32_t>(p_data[0]) << 24) |
		(static_cast<std::uint32_t>(p_data[1]) << 16) |
		(static_cast<std::uint32_t>(p_data[2]) << 8) |
		static_cast<std::uint32_t>(p_data[3]);
}

using namespace ExifAdapter;

//------------------------------------------------------------------------------
Mp4MetadataFilter::Mp4MetadataFilter()
{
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
Mp4MetadataFilter::~Mp4MetadataFilter()
{
}

//------------------------------------------------------------------------------
void Mp4MetadataFilter::ProcessFile(const std::string& path) {
	const int fd = open(path.c_str(), O_RDWR);
	if (fd == -1) {
		const std::string msg = "Failed to open file " + path;
		throw MetadataFilter::Exception(msg);
	}

	try {
		const auto read_exact = [fd](
			void* buffer,
			std::size_t size,
			off_t offset) {
			std::uint8_t* data = static_cast<std::uint8_t*>(buffer);

			while (size > 0) {
				const ssize_t count = pread(fd, data, size, offset);

				if (count == -1) {
					if (errno == EINTR)
						continue;
					return false;
				}

				if (count == 0)
					return false;

				data += count;
				size -= static_cast<std::size_t>(count);
				offset += count;
			}

			return true;
		};

		struct stat statbuf;

		if (fstat(fd, &statbuf) == -1) {
			const std::string msg = "Failed to get file size of " +
				path + ": " + std::strerror(errno);
			throw MetadataFilter::Exception(msg);
		}

		const off_t file_size = statbuf.st_size;

		if (file_size < 12)
			throw MetadataFilter::Exception("Invalid file size");

		std::array<std::uint8_t, 12> ftyp = {};

		if (!read_exact(ftyp.data(), ftyp.size(), 0))
			throw MetadataFilter::Exception("Failed to read header");

		if (!IsFtypSupported(
			reinterpret_cast<const char*>(ftyp.data() + 4)))
			throw MetadataFilter::Exception("File format is not supported");

		constexpr std::size_t atom_header_size = 8;
		std::array<std::uint8_t, atom_header_size> atom = {};

		off_t position = 0;

		while (position < file_size) {
			const off_t remaining = file_size - position;

			if (remaining < static_cast<off_t>(atom_header_size))
				throw MetadataFilter::Exception("Incomplete atom header");

			if (!read_exact(atom.data(), atom.size(), position))
				throw MetadataFilter::Exception("Failed to read atom");

			const std::uint32_t atom_size = ReadBE32(atom.data());
			const std::string atom_type(
				reinterpret_cast<const char*>(atom.data() + 4), 4);

			if (atom_size < atom_header_size ||
				static_cast<std::uint64_t>(atom_size) >
					static_cast<std::uint64_t>(remaining))
				throw MetadataFilter::Exception("Failed to parse");

			if (atom_type == "moov") {
				const long page_size_value = sysconf(_SC_PAGE_SIZE);

				if (page_size_value <= 0)
					throw MetadataFilter::Exception("Failed to get page size");

				const off_t page_size = static_cast<off_t>(page_size_value);
				const off_t pa_offset = position - position % page_size;
				const off_t map_delta = position - pa_offset;

				const std::uintmax_t map_delta_size =
					static_cast<std::uintmax_t>(map_delta);
				const std::uintmax_t max_size =
					static_cast<std::uintmax_t>(
						std::numeric_limits<std::size_t>::max());

				if (map_delta_size > max_size ||
					static_cast<std::uintmax_t>(atom_size) >
						max_size - map_delta_size)
					throw MetadataFilter::Exception("Invalid mapping size");

				const std::size_t mapping_size =
					static_cast<std::size_t>(map_delta_size + atom_size);

				void* mapped = mmap(
					nullptr,
					mapping_size,
					PROT_READ | PROT_WRITE,
					MAP_SHARED,
					fd,
					pa_offset);

				if (mapped == MAP_FAILED)
					throw MetadataFilter::Exception("Failed to map moov atom");

				std::uint8_t* moov =
					static_cast<std::uint8_t*>(mapped) +
					static_cast<std::size_t>(map_delta);

				try {
					ProcessMoov(moov, atom_size);
				} catch (...) {
					munmap(mapped, mapping_size);
					throw;
				}

				if (munmap(mapped, mapping_size) == -1)
					throw MetadataFilter::Exception("Failed to unmap moov atom");

				break;
			}

			position += static_cast<off_t>(atom_size);
		}
	}
	catch (...) {
		close(fd);
		throw;
	}

	close(fd);
}

//------------------------------------------------------------------------------
void Mp4MetadataFilter::ProcessMemory(std::uint8_t** buffer, libecap::size_type* size)
{
	if (*size == 0)	throw MetadataFilter::Exception("Invalid buffer size");

	std::uint8_t* data = *buffer;
	const std::uint64_t data_size = static_cast<std::uint64_t>(*size);
	std::uint64_t position = 0;

	while (data_size - position >= 8) {
		const std::uint32_t atom_size = ReadBE32(data + position);

		if (atom_size < 8 ||
			static_cast<std::uint64_t>(atom_size) > data_size - position)
			throw MetadataFilter::Exception("Failed to parse");

		if (data[position + 4] == 'm' &&
			data[position + 5] == 'o' &&
			data[position + 6] == 'o' &&
			data[position + 7] == 'v')
			ProcessMoov(data + position, atom_size);

		position += atom_size;
	}

	if (position != data_size)
		throw MetadataFilter::Exception("Incomplete atom header");
}

//------------------------------------------------------------------------------
bool Mp4MetadataFilter::CanProcess(const std::string& path) const
{
	std::ifstream file(path, std::ios::binary);

	if (!file) {
		Log(libecap::flXaction | libecap::ilNormal)
			<< "can't open mp4 file";
		return false;
	}

	file.seekg(4, std::ios::beg);

	if (!file) {
		Log(libecap::flXaction | libecap::ilNormal)
			<< "can't seek mp4 file";
		return false;
	}

	std::array<char, 8> atom = {};

	file.read(atom.data(), atom.size());

	if (file.gcount() != static_cast<std::streamsize>(atom.size())) {
		Log(libecap::flXaction | libecap::ilNormal)
			<< "can't read mp4 file";
		return false;
	}

	return IsFtypSupported(atom.data());
}

//------------------------------------------------------------------------------
bool Mp4MetadataFilter::CanProcess(std::uint8_t* buffer, libecap::size_type size) const
{
	if (size < 12) return false;

	return IsFtypSupported(reinterpret_cast<char *>(&buffer[4]));
}

//------------------------------------------------------------------------------
bool Mp4MetadataFilter::IsFtypSupported(const char* atom) const
{
	if (atom[0] != 'f' || atom[1] != 't' ||
		atom[2] != 'y' || atom[3] != 'p') {
		Log(libecap::flXaction | libecap::ilDebug) << "no ftyp";
		return false;
	}

	const char* atom_type = &atom[4];

	if (atom_type[0] == '3' && atom_type[1] == 'g' && atom_type[2] == 'p')
		return true;

	if (atom_type[0] == 'q' && atom_type[1] == 't')
		return true;

	if (atom_type[0] == 'i' && atom_type[1] == 's' && atom_type[2] == 'o')
		return true;

	if (atom_type[0] == 'M' && atom_type[1] == '4' && atom_type[2] == 'A')
		return true;

	return false;
}

//------------------------------------------------------------------------------
void Mp4MetadataFilter::ProcessMoov(std::uint8_t* moov,	std::uint64_t size)
{
	if (size < 8) throw MetadataFilter::Exception("Invalid moov size");

	const std::uint32_t moov_atom_size = ReadBE32(moov);
	const std::string moov_atom_type(
		reinterpret_cast<const char*>(moov + 4), 4);

	if (moov_atom_type != "moov" ||
		moov_atom_size < 8 ||
		moov_atom_size > size)
		throw MetadataFilter::Exception("Invalid moov atom");

	std::uint64_t position = 8;

	while (position < moov_atom_size) {
		if (moov_atom_size - position < 8)
			throw MetadataFilter::Exception("Incomplete moov child header");

		const std::uint32_t atom_size = ReadBE32(moov + position);
		const std::string atom_type(
			reinterpret_cast<const char*>(moov + position + 4), 4);

		if (atom_size < 8 ||
			atom_size > moov_atom_size - position)
			throw MetadataFilter::Exception("Failed to parse moov children");

		if (atom_type == "meta" || atom_type == "udta") {
			std::memcpy(moov + position + 4, "free", 4);
			std::memset(moov + position + 8, 0, atom_size - 8);
		}

		position += atom_size;
	}
}

//------------------------------------------------------------------------------
bool Mp4MetadataFilter::SupportsInMemoryProcessing() const
{
	return true;
}

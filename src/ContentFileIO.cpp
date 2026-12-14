#include "ContentFileIO.hpp"

#include <cerrno>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <fcntl.h>
#include <algorithm>
#include <limits>
#include <string>
#include <sys/mman.h>
#include <sys/stat.h>
#include <unistd.h>

#include <libecap/common/errors.h>

#include "Config.hpp"
#include "Log.hpp"

using namespace ExifAdapter;

namespace {

const std::size_t initial_window_size = 64 * 1024;
const std::size_t maximum_window_size = 1024 * 1024;

class MappedAreaDetails : public libecap::AreaDetails {
public:
	MappedAreaDetails(int fd, off_t offset, std::size_t size)
		: mapping(MAP_FAILED), start(0), length(0) {
		const long page_size = ::sysconf(_SC_PAGESIZE);
		if (page_size <= 0)
			throw libecap::TextException("Failed to determine memory page size");

		const off_t aligned_offset = offset - offset % page_size;
		const std::size_t delta = static_cast<std::size_t>(offset - aligned_offset);
		if (size > std::numeric_limits<std::size_t>::max() - delta)
			throw libecap::TextException("Memory mapping size overflow");

		length = delta + size;
		mapping = ::mmap(0, length, PROT_READ, MAP_PRIVATE, fd, aligned_offset);
		if (mapping == MAP_FAILED)
			throw libecap::TextException(
				std::string("Failed to map content file: ") + std::strerror(errno));
		start = static_cast<char*>(mapping) + delta;
	}

	~MappedAreaDetails() override {
		if (mapping != MAP_FAILED)
			::munmap(mapping, length);
	}

	char* GetAreaStart() const { return start; }

private:
	void* mapping;
	char* start;
	std::size_t length;
};

void CopyFile(int source_fd, int destination_fd)
{
	struct stat statbuf;
	if (::fstat(source_fd, &statbuf) == -1)
		throw libecap::TextException(
			std::string("Failed to get transaction input size: ") +
			std::strerror(errno));
	if (statbuf.st_size < 0 ||
		static_cast<std::uintmax_t>(statbuf.st_size) >
			static_cast<std::uintmax_t>(std::numeric_limits<std::size_t>::max()))
		throw libecap::TextException("Invalid transaction input size");
	if (statbuf.st_size == 0)
		return;

	if (::ftruncate(destination_fd, statbuf.st_size) == -1)
		throw libecap::TextException(
			std::string("Failed to size transaction file: ") +
			std::strerror(errno));

	void* source_mapping = ::mmap(0, static_cast<std::size_t>(statbuf.st_size),
		PROT_READ, MAP_PRIVATE, source_fd, 0);
	if (source_mapping == MAP_FAILED)
		throw libecap::TextException(
			std::string("Failed to map transaction input: ") +
			std::strerror(errno));

	void* destination_mapping = ::mmap(0, static_cast<std::size_t>(statbuf.st_size),
		PROT_WRITE, MAP_SHARED, destination_fd, 0);
	if (destination_mapping == MAP_FAILED) {
		const int error = errno;
		::munmap(source_mapping, static_cast<std::size_t>(statbuf.st_size));
		throw libecap::TextException(
			std::string("Failed to map transaction file: ") +
			std::strerror(error));
	}

	const std::size_t size = static_cast<std::size_t>(statbuf.st_size);
	std::memcpy(destination_mapping, source_mapping, size);
	const int sync_result = ::msync(destination_mapping, size, MS_SYNC);
	const int sync_error = errno;
	const int destination_unmap_result = ::munmap(destination_mapping, size);
	const int destination_unmap_error = errno;
	::munmap(source_mapping, size);
	if (sync_result == -1)
		throw libecap::TextException(
			std::string("Failed to sync transaction file: ") +
			std::strerror(sync_error));
	if (destination_unmap_result == -1)
		throw libecap::TextException(
			std::string("Failed to unmap transaction file: ") +
			std::strerror(destination_unmap_error));
}

std::string TransactionPath(const std::string& path)
{
	const std::string::size_type slash = path.find_last_of('/');
	const std::string directory = slash == std::string::npos ? "." :
		(slash == 0 ? "/" : path.substr(0, slash));
	return directory + "/.exif-XXXXXX";
}

}

//------------------------------------------------------------------------------
libecap::shared_ptr<ContentFileIO> ContentFileIO::FromTemporaryFile()
{
	const std::string tmp_filename_format =
		Config::GetConfig()->GetTemporaryFilenameFormat();

	if (tmp_filename_format.empty())
		throw libecap::TextException("EXIF-eCAP: empty temporary filename format");

	std::string filename = tmp_filename_format;

	const int fd = ::mkstemp(&filename[0]);
	if (fd == -1) {
		const int error = errno;
		const std::string msg =
			"failed to create temporary file with format " +
			tmp_filename_format + ": " + std::strerror(error);

		Log(libecap::flXaction | libecap::ilNormal) << msg;
		throw libecap::TextException(msg);
	}

	try {
		return libecap::shared_ptr<ContentFileIO>(
			new ContentFileIO(fd, filename));
	} catch (...) {
		::close(fd);
		std::remove(filename.c_str());
		throw;
	}
}

//------------------------------------------------------------------------------
ContentFileIO::ContentFileIO(int fd, const std::string& filename)
	: fd(fd), offset(0), file_size(0), mapped_offset(0), mapped_size(0),
	  window_size(initial_window_size), last_read_end(0), has_last_read(false),
	  mapped_start(0), filename(filename) {}

//------------------------------------------------------------------------------
ContentFileIO::~ContentFileIO() {
	CloseFile();
	RemoveFile();
}

//------------------------------------------------------------------------------
libecap::size_type ContentFileIO::Write(const libecap::Area& data)
{
	if (fd == -1)
		OpenFile();

	libecap::size_type total_written = 0;

	while (total_written < data.size) {
		const ssize_t written = ::write(
			fd,
			data.start + total_written,
			data.size - total_written);

		if (written == -1) {
			if (errno == EINTR)
				continue;

			const int error = errno;
			const std::string msg =
				"Failed to write to file " + filename +
				": " + std::strerror(error);

			Log(libecap::flXaction | libecap::ilNormal) << msg;
			throw libecap::TextException(msg);
		}

		if (written == 0) {
			const std::string msg =
				"Failed to write to file " + filename +
				": zero-length write";

			Log(libecap::flXaction | libecap::ilNormal) << msg;
			throw libecap::TextException(msg);
		}

		total_written += static_cast<libecap::size_type>(written);
		file_size += static_cast<std::uint64_t>(written);
	}

	return total_written;
}

//------------------------------------------------------------------------------
void ContentFileIO::Shift(libecap::size_type bytes)
{
	offset += bytes;
}

//------------------------------------------------------------------------------
void ContentFileIO::ResetOffset()
{
	offset = 0;
	current_mapping.reset();
	mapped_start = 0;
	mapped_offset = 0;
	mapped_size = 0;
	has_last_read = false;
	window_size = initial_window_size;
}

//------------------------------------------------------------------------------
libecap::Area ContentFileIO::Read(libecap::size_type offset, libecap::size_type size)
{
	if (size == 0)
		return libecap::Area();

	Must(fd != -1);

	if (offset > std::numeric_limits<libecap::size_type>::max() - this->offset)
		return libecap::Area();

	const std::uint64_t position = this->offset + offset;
	if (position >= file_size)
		return libecap::Area();

	const std::uint64_t available = file_size - position;
	const std::size_t read_size = static_cast<std::size_t>(
		std::min<std::uint64_t>(size, available));
	if (position > static_cast<std::uint64_t>(std::numeric_limits<off_t>::max()))
		return libecap::Area();

	bool mapping_contains_read = false;
	if (current_mapping && position >= mapped_offset) {
		const std::uint64_t mapping_offset = position - mapped_offset;
		mapping_contains_read = mapping_offset <= mapped_size &&
			read_size <= mapped_size - static_cast<std::size_t>(mapping_offset);
	}

	if (!mapping_contains_read) {
		if (has_last_read && position == last_read_end)
			window_size = std::min(window_size * 2, maximum_window_size);
		else if (has_last_read)
			window_size = initial_window_size;

		const std::size_t mapping_size = std::max(window_size, read_size);
		const std::size_t available_size = static_cast<std::size_t>(
			std::min<std::uint64_t>(available,
				std::numeric_limits<std::size_t>::max()));
		const std::size_t actual_mapping_size =
			std::min(mapping_size, available_size);
		window_size = std::min(actual_mapping_size, maximum_window_size);
		libecap::shared_ptr<MappedAreaDetails> details(
			new MappedAreaDetails(fd, static_cast<off_t>(position),
				actual_mapping_size));

		current_mapping = details;
		mapped_offset = position;
		mapped_size = actual_mapping_size;
		mapped_start = details->GetAreaStart();
	}

	const std::size_t area_offset = static_cast<std::size_t>(position - mapped_offset);
	last_read_end = position + read_size;
	has_last_read = true;

	return libecap::Area(mapped_start + area_offset, read_size, current_mapping);
}

//------------------------------------------------------------------------------
void ContentFileIO::ApplyFilter(const libecap::shared_ptr<MetadataFilter>& filter)
{
	if (!filter)
		return;

	if (!filter->CanProcessFileThreadSafe(filename)) {
		Log(libecap::flXaction | libecap::ilDebug)
			<< "content does not match the selected metadata filter; bypassing filter";
		return;
	}

	CloseFile();

	std::string temporary_path = TransactionPath(filename);
	int source = ::open(filename.c_str(), O_RDONLY);
	if (source == -1) {
		const int error = errno;
		OpenFile();
		throw libecap::TextException(
			std::string("Failed to open transaction input: ") +
			std::strerror(error));
	}

	int destination = ::mkstemp(&temporary_path[0]);
	if (destination == -1) {
		const int error = errno;
		::close(source);
		OpenFile();
		throw libecap::TextException(
			std::string("Failed to create transaction file: ") +
			std::strerror(error));
	}

	try {
		CopyFile(source, destination);
		const int source_close_result = ::close(source);
		const int source_close_error = errno;
		source = -1;
		if (source_close_result == -1)
			throw libecap::TextException(
				std::string("Failed to close transaction input: ") +
				std::strerror(source_close_error));

		const int destination_close_result = ::close(destination);
		const int destination_close_error = errno;
		destination = -1;
		if (destination_close_result == -1)
			throw libecap::TextException(
				std::string("Failed to close transaction file: ") +
				std::strerror(destination_close_error));

		filter->ProcessFileThreadSafe(temporary_path);

		if (::rename(temporary_path.c_str(), filename.c_str()) == -1)
			throw libecap::TextException(
				std::string("Failed to commit metadata transaction: ") +
				std::strerror(errno));
	} catch (...) {
		if (source != -1)
			::close(source);
		if (destination != -1)
			::close(destination);
		::unlink(temporary_path.c_str());
		OpenFile();
		throw;
	}

	OpenFile();
}

//------------------------------------------------------------------------------
std::uint64_t ContentFileIO::GetLength() const
{
	return file_size;
}

//------------------------------------------------------------------------------
void ContentFileIO::OpenFile()
{
	fd = ::open(filename.c_str(), O_RDONLY);
	if (fd == -1) {
		const int error = errno;
		const std::string msg =
			"Failed to open file " + filename +
			": " + std::strerror(error);

		Log(libecap::flXaction | libecap::ilNormal) << msg;
		throw libecap::TextException(msg);
	}

	struct stat statbuf;
	if (::fstat(fd, &statbuf) == -1) {
		const int error = errno;
		::close(fd);
		fd = -1;
		throw libecap::TextException(
			std::string("Failed to get file size of ") + filename +
			": " + std::strerror(error));
	}
	if (statbuf.st_size < 0) {
		::close(fd);
		fd = -1;
		throw libecap::TextException("Invalid content file size");
	}

	file_size = static_cast<std::uint64_t>(statbuf.st_size);
	current_mapping.reset();
	mapped_start = 0;
	mapped_offset = 0;
	mapped_size = 0;
	has_last_read = false;
	window_size = initial_window_size;
}

//------------------------------------------------------------------------------
void ContentFileIO::CloseFile()
{
	current_mapping.reset();
	mapped_start = 0;
	mapped_offset = 0;
	mapped_size = 0;
	has_last_read = false;
	window_size = initial_window_size;

	if (fd != -1) {
		const int result = ::close(fd);
		const int error = errno;

		fd = -1;

		if (result != 0) {
			Log(libecap::flXaction | libecap::ilNormal)
				<< "failed to close file "
				<< filename << ": "
				<< std::strerror(error);
		}
	}
}

//------------------------------------------------------------------------------
void ContentFileIO::RemoveFile()
{
	if (!filename.empty()) {
		if (std::remove(filename.c_str()) != 0) {
			const int error = errno;

			Log(libecap::flXaction | libecap::ilDebug)
				<< "failed to remove file "
				<< filename << ": "
				<< std::strerror(error);
		}

		filename.clear();
	}
}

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
	: fd(fd), offset(0), filename(filename) {}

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
}

//------------------------------------------------------------------------------
libecap::Area ContentFileIO::Read(libecap::size_type offset, libecap::size_type size)
{
	if (size == 0)
		return libecap::Area();

	Must(fd != -1);

	if (offset > std::numeric_limits<libecap::size_type>::max() - this->offset)
		return libecap::Area();

	const libecap::size_type position = this->offset + offset;

	struct stat statbuf;
	if (::fstat(fd, &statbuf) == -1) {
		const int error = errno;
		throw libecap::TextException(
			std::string("Failed to get file size of ") + filename +
			": " + std::strerror(error));
	}
	if (statbuf.st_size < 0)
		throw libecap::TextException("Invalid content file size");
	if (position >= static_cast<libecap::size_type>(statbuf.st_size))
		return libecap::Area();

	const libecap::size_type available =
		static_cast<libecap::size_type>(statbuf.st_size) - position;
	const libecap::size_type mapped_size = std::min(size, available);
	if (position > static_cast<libecap::size_type>(std::numeric_limits<off_t>::max()) ||
		mapped_size > std::numeric_limits<std::size_t>::max())
		return libecap::Area();

	libecap::shared_ptr<MappedAreaDetails> details(
		new MappedAreaDetails(fd, static_cast<off_t>(position),
			static_cast<std::size_t>(mapped_size)));

	return libecap::Area(
		details->GetAreaStart(), mapped_size, details);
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
	struct stat statbuf;

	if (::fstat(fd, &statbuf) == -1) {
		const int error = errno;
		const std::string msg =
			"Failed to get file size of " +
			filename + ": " + std::strerror(error);

		Log(libecap::flXaction | libecap::ilNormal) << msg;
		throw libecap::TextException(msg);
	}

	return static_cast<std::uint64_t>(statbuf.st_size);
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
}

//------------------------------------------------------------------------------
void ContentFileIO::CloseFile()
{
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

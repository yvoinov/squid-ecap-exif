#include "ContentFileIO.hpp"

#include <cerrno>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <exception>
#include <fcntl.h>
#include <algorithm>
#include <limits>
#include <string>
#include <sys/mman.h>
#include <sys/stat.h>
#include <unistd.h>

#include <libecap/common/errors.h>

#include "Config.hpp"
#include "Constants.hpp"
#include "Log.hpp"

using namespace ExifAdapter;

namespace {

class MappedAreaDetails : public libecap::AreaDetails {
public:
	MappedAreaDetails(int fd, off_t offset, std::size_t size, std::string& error)
		: mapping(MAP_FAILED), start(0), length(0) {
		const long page_size = ::sysconf(_SC_PAGESIZE);
		if (page_size <= 0) {
			error = "Failed to determine memory page size";
			return;
		}

		const off_t aligned_offset = offset - offset % page_size;
		const std::size_t delta = static_cast<std::size_t>(offset - aligned_offset);
		if (size > std::numeric_limits<std::size_t>::max() - delta) {
			error = "Memory mapping size overflow";
			return;
		}

		length = delta + size;
		mapping = ::mmap(0, length, PROT_READ, MAP_PRIVATE, fd, aligned_offset);
		if (mapping == MAP_FAILED) {
			error = std::string("Failed to map content file: ") + std::strerror(errno);
			return;
		}
		start = static_cast<char*>(mapping) + delta;
	}

	~MappedAreaDetails() override {
		if (mapping != MAP_FAILED) ::munmap(mapping, length);
	}

	bool IsValid() const { return mapping != MAP_FAILED; }
	char* GetAreaStart() const { return start; }

private:
	void* mapping;
	char* start;
	std::size_t length;
};

bool CopyFile(int source_fd, int destination_fd, std::string& error)
{
	struct stat statbuf;
	if (::fstat(source_fd, &statbuf) == -1) {
		error = std::string("Failed to get transaction input size: ") +
			std::strerror(errno);
		return false;
	}
	if (statbuf.st_size < 0 ||
		static_cast<std::uintmax_t>(statbuf.st_size) >
			static_cast<std::uintmax_t>(std::numeric_limits<std::size_t>::max())) {
		error = "Invalid transaction input size";
		return false;
	}
	if (statbuf.st_size == 0) return true;

	if (::ftruncate(destination_fd, statbuf.st_size) == -1) {
		error = std::string("Failed to size transaction file: ") +
			std::strerror(errno);
		return false;
	}

	const std::size_t size = static_cast<std::size_t>(statbuf.st_size);
	void* source_mapping = ::mmap(0, size, PROT_READ, MAP_PRIVATE, source_fd, 0);
	if (source_mapping == MAP_FAILED) {
		error = std::string("Failed to map transaction input: ") +
			std::strerror(errno);
		return false;
	}

	void* destination_mapping = ::mmap(0, size, PROT_WRITE, MAP_SHARED, destination_fd, 0);
	if (destination_mapping == MAP_FAILED) {
		const int system_error = errno;
		::munmap(source_mapping, size);
		error = std::string("Failed to map transaction file: ") +
			std::strerror(system_error);
		return false;
	}

	std::memcpy(destination_mapping, source_mapping, size);
	const int sync_result = ::msync(destination_mapping, size, MS_SYNC);
	const int sync_error = errno;
	const int destination_unmap_result = ::munmap(destination_mapping, size);
	const int destination_unmap_error = errno;
	::munmap(source_mapping, size);
	if (sync_result == -1) {
		error = std::string("Failed to sync transaction file: ") +
			std::strerror(sync_error);
		return false;
	}
	if (destination_unmap_result == -1) {
		error = std::string("Failed to unmap transaction file: ") +
			std::strerror(destination_unmap_error);
		return false;
	}
	return true;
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

	if (tmp_filename_format.empty()) {
		Log(libecap::flXaction | libecap::ilNormal)
			<< "EXIF-eCAP: empty temporary filename format";
		return libecap::shared_ptr<ContentFileIO>();
	}

	std::string filename = tmp_filename_format;
	const int fd = ::mkstemp(&filename[0]);
	if (fd == -1) {
		const int system_error = errno;
		Log(libecap::flXaction | libecap::ilNormal)
			<< "failed to create temporary file with format " << tmp_filename_format
			<< ": " << std::strerror(system_error);
		return libecap::shared_ptr<ContentFileIO>();
	}

	try {
		return libecap::shared_ptr<ContentFileIO>(new ContentFileIO(fd, filename));
	} catch (...) {
		::close(fd);
		std::remove(filename.c_str());
		return libecap::shared_ptr<ContentFileIO>();
	}
}

//------------------------------------------------------------------------------
ContentFileIO::ContentFileIO(int fd, const std::string& filename)
	: fd(fd), offset(0), file_size(0), mapped_offset(0), mapped_size(0),
	  window_size(Constants::initial_window_size), last_read_end(0), has_last_read(false),
	  mapped_start(0), filename(filename) {}

//------------------------------------------------------------------------------
ContentFileIO::~ContentFileIO() {
	CloseFile();
	RemoveFile();
}

//------------------------------------------------------------------------------
libecap::size_type ContentFileIO::Write(const libecap::Area& data)
{
	if (fd == -1) {
		std::string error;
		if (!OpenFile(error)) {
			Log(libecap::flXaction | libecap::ilNormal) << error;
			return 0;
		}
	}

	libecap::size_type total_written = 0;
	while (total_written < data.size) {
		const ssize_t written = ::write(fd, data.start + total_written,
			data.size - total_written);
		if (written == -1) {
			if (errno == EINTR) continue;
			Log(libecap::flXaction | libecap::ilNormal)
				<< "Failed to write to file " << filename << ": " << std::strerror(errno);
			return total_written;
		}
		if (written == 0) {
			Log(libecap::flXaction | libecap::ilNormal)
				<< "Failed to write to file " << filename << ": zero-length write";
			return total_written;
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
	window_size = Constants::initial_window_size;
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
			window_size = std::min(window_size * 2, Constants::max_window_size);
		else if (has_last_read)
			window_size = Constants::initial_window_size;

		const std::size_t mapping_size = std::max(window_size, read_size);
		const std::size_t available_size = static_cast<std::size_t>(
			std::min<std::uint64_t>(available,
				std::numeric_limits<std::size_t>::max()));
		const std::size_t actual_mapping_size =
			std::min(mapping_size, available_size);
		window_size = std::min(actual_mapping_size, Constants::max_window_size);
		std::string error;
		libecap::shared_ptr<MappedAreaDetails> details;
		try {
			details.reset(new MappedAreaDetails(fd, static_cast<off_t>(position),
				actual_mapping_size, error));
		} catch (const std::exception& exception) {
			read_error = exception.what();
			return libecap::Area();
		} catch (...) {
			read_error = "unknown error while mapping content file";
			return libecap::Area();
		}
		if (!details->IsValid()) {
			read_error = error;
			Log(libecap::flXaction | libecap::ilNormal) << error;
			return libecap::Area();
		}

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
ContentIO::FilterResult ContentFileIO::ApplyFilter(
	const libecap::shared_ptr<MetadataFilter>& filter, std::string& error)
{
	if (!filter)
		return FilterResult::Success;

	if (!filter->CanProcessFileThreadSafe(filename)) {
		Log(libecap::flXaction | libecap::ilDebug)
			<< "content does not match the selected metadata filter; bypassing filter";
		return FilterResult::Success;
	}

	CloseFile();

	std::string temporary_path = TransactionPath(filename);
	int source = ::open(filename.c_str(), O_RDONLY);
	if (source == -1) {
		const int system_error = errno;
		error = std::string("Failed to open transaction input: ") +
			std::strerror(system_error);
		std::string reopen_error;
		if (!OpenFile(reopen_error)) error += "; " + reopen_error;
		return FilterResult::Failed;
	}

	int destination = ::mkstemp(&temporary_path[0]);
	if (destination == -1) {
		const int system_error = errno;
		::close(source);
		error = std::string("Failed to create transaction file: ") +
			std::strerror(system_error);
		std::string reopen_error;
		if (!OpenFile(reopen_error)) error += "; " + reopen_error;
		return FilterResult::Failed;
	}

	try {
		if (!CopyFile(source, destination, error)) {
			::close(source);
			source = -1;
			::close(destination);
			destination = -1;
			::unlink(temporary_path.c_str());
			std::string reopen_error;
			if (!OpenFile(reopen_error)) error += "; " + reopen_error;
			return FilterResult::Failed;
		}
		const int source_close_result = ::close(source);
		const int source_close_error = errno;
		source = -1;
		if (source_close_result == -1) {
			error = std::string("Failed to close transaction input: ") +
				std::strerror(source_close_error);
			::close(destination);
			destination = -1;
			::unlink(temporary_path.c_str());
			std::string reopen_error;
			if (!OpenFile(reopen_error)) error += "; " + reopen_error;
			return FilterResult::Failed;
		}

		const int destination_close_result = ::close(destination);
		const int destination_close_error = errno;
		destination = -1;
		if (destination_close_result == -1) {
			error = std::string("Failed to close transaction file: ") +
				std::strerror(destination_close_error);
			::unlink(temporary_path.c_str());
			std::string reopen_error;
			if (!OpenFile(reopen_error)) error += "; " + reopen_error;
			return FilterResult::Failed;
		}

		if (!filter->ProcessFileThreadSafe(temporary_path, error)) {
			::unlink(temporary_path.c_str());
			std::string reopen_error;
			if (!OpenFile(reopen_error)) {
				error += "; " + reopen_error;
				return FilterResult::Failed;
			}
			return FilterResult::FilterFailed;
		}

		if (::rename(temporary_path.c_str(), filename.c_str()) == -1) {
			error = std::string("Failed to commit metadata transaction: ") +
				std::strerror(errno);
			::unlink(temporary_path.c_str());
			std::string reopen_error;
			if (!OpenFile(reopen_error)) error += "; " + reopen_error;
			return FilterResult::Failed;
		}
	} catch (const std::exception& exception) {
		if (source != -1)
			::close(source);
		if (destination != -1)
			::close(destination);
		::unlink(temporary_path.c_str());
		error = exception.what();
		std::string reopen_error;
		if (!OpenFile(reopen_error)) error += "; " + reopen_error;
		return FilterResult::Failed;
	} catch (...) {
		if (source != -1)
			::close(source);
		if (destination != -1)
			::close(destination);
		::unlink(temporary_path.c_str());
		error = "unknown error while applying file metadata filter";
		std::string reopen_error;
		if (!OpenFile(reopen_error)) error += "; " + reopen_error;
		return FilterResult::Failed;
	}

	if (!OpenFile(error)) return FilterResult::Failed;
	return FilterResult::Success;
}

//------------------------------------------------------------------------------
std::uint64_t ContentFileIO::GetLength() const
{
	return file_size;
}

//------------------------------------------------------------------------------
bool ContentFileIO::OpenFile(std::string& error)
{
	fd = ::open(filename.c_str(), O_RDONLY);
	if (fd == -1) {
		error = std::string("Failed to open file ") + filename +
			": " + std::strerror(errno);
		return false;
	}

	struct stat statbuf;
	if (::fstat(fd, &statbuf) == -1) {
		const int system_error = errno;
		::close(fd);
		fd = -1;
		error = std::string("Failed to get file size of ") + filename +
			": " + std::strerror(system_error);
		return false;
	}
	if (statbuf.st_size < 0) {
		::close(fd);
		fd = -1;
		error = "Invalid content file size";
		return false;
	}

	file_size = static_cast<std::uint64_t>(statbuf.st_size);
	current_mapping.reset();
	mapped_start = 0;
	mapped_offset = 0;
	mapped_size = 0;
	has_last_read = false;
	window_size = Constants::initial_window_size;
	read_error.clear();
	return true;
}

//------------------------------------------------------------------------------
bool ContentFileIO::HasError(std::string& error) const
{
	if (read_error.empty()) return false;
	error = read_error;
	return true;
}

//------------------------------------------------------------------------------
void ContentFileIO::CloseFile()
{
	current_mapping.reset();
	mapped_start = 0;
	mapped_offset = 0;
	mapped_size = 0;
	has_last_read = false;
	window_size = Constants::initial_window_size;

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

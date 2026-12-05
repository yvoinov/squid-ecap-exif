#include "ContentFileIO.hpp"

#include <cerrno>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <fcntl.h>
#include <limits>
#include <sys/stat.h>
#include <unistd.h>

#include <libecap/common/errors.h>

#include "Config.hpp"
#include "Log.hpp"
#include "MemoryAreaDetails.hpp"

using namespace ExifAdapter;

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
ContentFileIO::~ContentFileIO()
{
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
libecap::Area ContentFileIO::Read(
	libecap::size_type offset,
	libecap::size_type size)
{
	if (size == 0)
		return libecap::Area();

	Must(fd != -1);

	if (offset > std::numeric_limits<libecap::size_type>::max() - this->offset)
		return libecap::Area();

	const libecap::size_type position = this->offset + offset;
	Must(::lseek(fd, position, SEEK_SET) != -1);

	libecap::shared_ptr<MemoryAreaDetails> details(
		new MemoryAreaDetails(size));

	ssize_t result;

	do {
		result = ::read(fd, details->GetAreaStart(), size);
	} while (result == -1 && errno == EINTR);

	if (result == -1)
		return libecap::Area();

	return libecap::Area(
		details->GetAreaStart(),
		static_cast<libecap::size_type>(result),
		details);
}

//------------------------------------------------------------------------------
void ContentFileIO::ApplyFilter(
	const libecap::shared_ptr<MetadataFilter>& filter)
{
	if (!filter)
		return;

	CloseFile();

	try {
		filter->ProcessFileThreadSafe(filename);
	} catch (...) {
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

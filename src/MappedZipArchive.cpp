#include "MappedZipArchive.hpp"

#include <algorithm>
#include <cerrno>
#include <cstdint>
#include <cstring>
#include <cstdio>
#include <cstdlib>
#include <limits>
#include <new>
#include <string>

#include <fcntl.h>
#include <sys/mman.h>
#include <sys/stat.h>
#include <unistd.h>


using namespace ExifAdapter;

namespace {

// libzip rewrites an archive through its source; the replacement stays isolated until commit.
struct SourceState {
	std::string path;
	std::string temporary_path;
	int input_fd;
	void* input_mapping;
	std::size_t input_size;
	std::size_t read_position;
	int output_fd;
	void* output_mapping;
	std::size_t output_size;
	std::size_t write_position;
	zip_error_t error;
};

void Unmap(void*& mapping, std::size_t size)
{
	if (mapping != MAP_FAILED) {
		::munmap(mapping, size);
		mapping = MAP_FAILED;
	}
}

bool CloseOutput(SourceState* state)
{
	bool success = true;
	if (state->output_mapping != MAP_FAILED) {
		if (state->output_size != 0 &&
			::msync(state->output_mapping, state->output_size, MS_SYNC) == -1) {
			zip_error_set(&state->error, ZIP_ER_WRITE, errno);
			success = false;
		}
		if (::munmap(state->output_mapping, state->output_size) == -1) {
			zip_error_set(&state->error, ZIP_ER_WRITE, errno);
			success = false;
		}
		state->output_mapping = MAP_FAILED;
	}
	if (state->output_fd != -1) {
		const int result = ::close(state->output_fd);
		const int error = errno;
		state->output_fd = -1;
		if (result == -1) {
			zip_error_set(&state->error, ZIP_ER_WRITE, error);
			success = false;
		}
	}
	return success;
}

void Cleanup(SourceState* state)
{
	Unmap(state->input_mapping, state->input_size);
	if (state->input_fd != -1)
		::close(state->input_fd);
	CloseOutput(state);
	if (!state->temporary_path.empty())
		::unlink(state->temporary_path.c_str());
	zip_error_fini(&state->error);
	delete state;
}

bool MapOutput(SourceState* state, std::size_t new_size)
{
	if (new_size == state->output_size) return true;

	if (state->output_mapping != MAP_FAILED) {
		if (state->output_size != 0 &&
			::msync(state->output_mapping, state->output_size, MS_SYNC) == -1) {
			zip_error_set(&state->error, ZIP_ER_WRITE, errno);
			return false;
		}
		if (::munmap(state->output_mapping, state->output_size) == -1) {
			zip_error_set(&state->error, ZIP_ER_WRITE, errno);
			return false;
		}
		state->output_mapping = MAP_FAILED;
	}
	if (static_cast<std::uintmax_t>(new_size) >
		static_cast<std::uintmax_t>(std::numeric_limits<off_t>::max())) {
		zip_error_set(&state->error, ZIP_ER_INVAL, EOVERFLOW);
		return false;
	}

	if (::ftruncate(state->output_fd, static_cast<off_t>(new_size)) == -1) {
		zip_error_set(&state->error, ZIP_ER_WRITE, errno);
		return false;
	}

	state->output_size = new_size;
	if (new_size == 0) return true;

	state->output_mapping = ::mmap(nullptr, new_size,
		PROT_READ | PROT_WRITE, MAP_SHARED, state->output_fd, 0);
	if (state->output_mapping == MAP_FAILED) {
		zip_error_set(&state->error, ZIP_ER_WRITE, errno);
		return false;
	}

	return true;
}

zip_int64_t SourceCallback(void* user_data, void* data,
	zip_uint64_t length, zip_source_cmd_t command)
{
	SourceState* state = static_cast<SourceState*>(user_data);

	try {
		switch (command) {
			case ZIP_SOURCE_OPEN:
				state->read_position = 0;
				return 0;

			case ZIP_SOURCE_READ: {
				const std::size_t available = state->read_position < state->input_size ?
					state->input_size - state->read_position : 0;
				const std::size_t bytes_read = static_cast<std::size_t>(
					std::min<zip_uint64_t>(length, available));
				if (bytes_read != 0)
					std::memcpy(data,
						static_cast<const char*>(state->input_mapping) + state->read_position,
						bytes_read);
				state->read_position += bytes_read;
				return static_cast<zip_int64_t>(bytes_read);
			}

			case ZIP_SOURCE_CLOSE:
				return 0;

			case ZIP_SOURCE_STAT: {
				if (length < sizeof(zip_stat_t)) {
					zip_error_set(&state->error, ZIP_ER_INVAL, 0);
					return -1;
				}
				zip_stat_t* stat = static_cast<zip_stat_t*>(data);
				zip_stat_init(stat);
				stat->size = state->input_size;
				stat->valid = ZIP_STAT_SIZE;
				return sizeof(zip_stat_t);
			}

			case ZIP_SOURCE_ERROR:
				return zip_error_to_data(&state->error, data, length);

			case ZIP_SOURCE_FREE:
				Cleanup(state);
				return 0;

			case ZIP_SOURCE_SEEK: {
				const zip_int64_t offset = zip_source_seek_compute_offset(
					state->read_position, state->input_size,
					data, length, &state->error);
				if (offset < 0)
					return -1;
				state->read_position = static_cast<std::size_t>(offset);
				return 0;
			}

			case ZIP_SOURCE_TELL:
				return static_cast<zip_int64_t>(state->read_position);

			case ZIP_SOURCE_SUPPORTS:
				return ZIP_SOURCE_SUPPORTS_SEEKABLE |
					zip_source_make_command_bitmap(
						ZIP_SOURCE_ACCEPT_EMPTY,
						ZIP_SOURCE_BEGIN_WRITE,
						ZIP_SOURCE_COMMIT_WRITE,
						ZIP_SOURCE_ROLLBACK_WRITE,
						ZIP_SOURCE_WRITE,
						ZIP_SOURCE_SEEK_WRITE,
						ZIP_SOURCE_TELL_WRITE,
						ZIP_SOURCE_REMOVE,
						-1);

			case ZIP_SOURCE_ACCEPT_EMPTY:
				return 0;

			case ZIP_SOURCE_BEGIN_WRITE: {
				state->temporary_path = state->path + ".zip-XXXXXX";
				state->output_fd = ::mkstemp(&state->temporary_path[0]);
				if (state->output_fd == -1) {
					zip_error_set(&state->error, ZIP_ER_OPEN, errno);
					state->temporary_path.clear();
					return -1;
				}
				state->output_size = 0;
				state->write_position = 0;
				return 0;
			}

			case ZIP_SOURCE_WRITE: {
				if (length > std::numeric_limits<std::size_t>::max() -
					state->write_position) {
					zip_error_set(&state->error, ZIP_ER_INVAL, EOVERFLOW);
					return -1;
				}
				if (length > static_cast<zip_uint64_t>(
					std::numeric_limits<zip_int64_t>::max())) {
					zip_error_set(&state->error, ZIP_ER_INVAL, EOVERFLOW);
					return -1;
				}
				const std::size_t end = state->write_position +
					static_cast<std::size_t>(length);
				if (static_cast<std::uintmax_t>(end) >
					static_cast<std::uintmax_t>(std::numeric_limits<zip_int64_t>::max())) {
					zip_error_set(&state->error, ZIP_ER_INVAL, EOVERFLOW);
					return -1;
				}
				if (end > state->output_size && !MapOutput(state, end))
					return -1;
				if (length != 0)
					std::memcpy(static_cast<char*>(state->output_mapping) +
						state->write_position, data, static_cast<std::size_t>(length));
				state->write_position = end;
				return static_cast<zip_int64_t>(length);
			}

			case ZIP_SOURCE_SEEK_WRITE: {
				zip_source_args_seek_t* args = ZIP_SOURCE_GET_ARGS(
					zip_source_args_seek_t, data, length, &state->error);
				if (!args)
					return -1;

				zip_int64_t base = 0;
				if (args->whence == SEEK_CUR)
					base = static_cast<zip_int64_t>(state->write_position);
				else if (args->whence == SEEK_END)
					base = static_cast<zip_int64_t>(state->output_size);
				else if (args->whence != SEEK_SET) {
					zip_error_set(&state->error, ZIP_ER_INVAL, 0);
					return -1;
				}

				if (args->offset < -base ||
					(args->offset > 0 && base >
						std::numeric_limits<zip_int64_t>::max() - args->offset)) {
					zip_error_set(&state->error, ZIP_ER_SEEK, EOVERFLOW);
					return -1;
				}
				const zip_int64_t target = base + args->offset;
				if (target < 0 || static_cast<std::uintmax_t>(target) >
					static_cast<std::uintmax_t>(std::numeric_limits<std::size_t>::max())) {
					zip_error_set(&state->error, ZIP_ER_SEEK, EOVERFLOW);
					return -1;
				}
				state->write_position = static_cast<std::size_t>(target);
				return 0;
			}

			case ZIP_SOURCE_TELL_WRITE:
				return static_cast<zip_int64_t>(state->write_position);

			case ZIP_SOURCE_COMMIT_WRITE: {
				if (!CloseOutput(state))
					return -1;

				const int committed_fd = ::open(state->temporary_path.c_str(), O_RDONLY);
				if (committed_fd == -1) {
					zip_error_set(&state->error, ZIP_ER_OPEN, errno);
					return -1;
				}

				struct stat statbuf;
				if (::fstat(committed_fd, &statbuf) == -1 || statbuf.st_size < 0 ||
					static_cast<std::uintmax_t>(statbuf.st_size) >
						static_cast<std::uintmax_t>(std::numeric_limits<std::size_t>::max()) ||
					static_cast<std::uintmax_t>(statbuf.st_size) >
						static_cast<std::uintmax_t>(std::numeric_limits<zip_int64_t>::max())) {
					const int error = errno ? errno : EOVERFLOW;
					::close(committed_fd);
					zip_error_set(&state->error, ZIP_ER_READ, error);
					return -1;
				}

				const std::size_t committed_size = static_cast<std::size_t>(statbuf.st_size);
				void* committed_mapping = MAP_FAILED;
				if (committed_size != 0) {
					committed_mapping = ::mmap(nullptr, committed_size,
						PROT_READ, MAP_PRIVATE, committed_fd, 0);
					if (committed_mapping == MAP_FAILED) {
						const int error = errno;
						::close(committed_fd);
						zip_error_set(&state->error, ZIP_ER_READ, error);
						return -1;
					}
				}

				if (::rename(state->temporary_path.c_str(), state->path.c_str()) == -1) {
					const int error = errno;
					Unmap(committed_mapping, committed_size);
					::close(committed_fd);
					zip_error_set(&state->error, ZIP_ER_RENAME, error);
					return -1;
				}

				Unmap(state->input_mapping, state->input_size);
				if (state->input_fd != -1)
					::close(state->input_fd);
				state->input_fd = committed_fd;
				state->input_mapping = committed_mapping;
				state->input_size = committed_size;
				state->read_position = 0;
				state->temporary_path.clear();
				return 0;
			}

			case ZIP_SOURCE_ROLLBACK_WRITE:
				CloseOutput(state);
				if (!state->temporary_path.empty()) {
					::unlink(state->temporary_path.c_str());
					state->temporary_path.clear();
				}
				return 0;

			case ZIP_SOURCE_REMOVE:
				if (::unlink(state->path.c_str()) == -1) {
					zip_error_set(&state->error, ZIP_ER_REMOVE, errno);
					return -1;
				}
				return 0;

			default:
				zip_error_set(&state->error, ZIP_ER_OPNOTSUPP, 0);
				return -1;
		}
	} catch (const std::bad_alloc&) {
		zip_error_set(&state->error, ZIP_ER_MEMORY, 0);
		return -1;
	} catch (...) {
		zip_error_set(&state->error, ZIP_ER_INTERNAL, 0);
		return -1;
	}
}

SourceState* CreateState(const std::string& path, std::string& error)
{
	SourceState* state = new (std::nothrow) SourceState;
	if (!state) {
		error = "Failed to allocate mapped ZIP state";
		return nullptr;
	}
	state->path = path;
	state->temporary_path.clear();
	state->input_fd = -1;
	state->input_mapping = MAP_FAILED;
	state->input_size = 0;
	state->read_position = 0;
	state->output_fd = -1;
	state->output_mapping = MAP_FAILED;
	state->output_size = 0;
	state->write_position = 0;
	zip_error_init(&state->error);

	state->input_fd = ::open(path.c_str(), O_RDONLY);
	if (state->input_fd == -1) {
		const int system_error = errno;
		Cleanup(state);
		error = std::string("Failed to open mapped ZIP input: ") + std::strerror(system_error);
		return nullptr;
	}

	struct stat statbuf;
	if (::fstat(state->input_fd, &statbuf) == -1) {
		const int system_error = errno;
		Cleanup(state);
		error = std::string("Failed to stat mapped ZIP input: ") + std::strerror(system_error);
		return nullptr;
	}
	if (statbuf.st_size < 0 ||
		static_cast<std::uintmax_t>(statbuf.st_size) >
			static_cast<std::uintmax_t>(std::numeric_limits<std::size_t>::max()) ||
		static_cast<std::uintmax_t>(statbuf.st_size) >
			static_cast<std::uintmax_t>(std::numeric_limits<zip_int64_t>::max())) {
		const int system_error = EOVERFLOW;
		Cleanup(state);
		error = std::string("Invalid mapped ZIP input size: ") + std::strerror(system_error);
		return nullptr;
	}

	state->input_size = static_cast<std::size_t>(statbuf.st_size);
	if (state->input_size != 0) {
		state->input_mapping = ::mmap(nullptr, state->input_size,
			PROT_READ, MAP_PRIVATE, state->input_fd, 0);
		if (state->input_mapping == MAP_FAILED) {
			const int system_error = errno;
			Cleanup(state);
			error = std::string("Failed to map ZIP input: ") + std::strerror(system_error);
			return nullptr;
		}
	}

	return state;
}

}

//------------------------------------------------------------------------------
MappedZipArchive::MappedZipArchive(
	const std::string& path, int flags, std::string& error) : archive(nullptr) {
	SourceState* state = CreateState(path, error);
	if (!state) return;

	zip_source_t* source = zip_source_function_create(SourceCallback, state, &state->error);
	if (!source) {
		error = std::string("Failed to create mapped ZIP source: ") +
			zip_error_strerror(&state->error);
		Cleanup(state);
		return;
	}

	zip_error_t zip_error;
	zip_error_init(&zip_error);
	archive = zip_open_from_source(source, flags, &zip_error);
	if (!archive) {
		error = std::string("Failed to open mapped ZIP archive: ") +
			zip_error_strerror(&zip_error);
		zip_error_fini(&zip_error);
		zip_source_free(source);
		return;
	}
	zip_error_fini(&zip_error);
}
//------------------------------------------------------------------------------
MappedZipArchive::~MappedZipArchive() {
	if (archive) zip_discard(archive);
}

//------------------------------------------------------------------------------
zip_t* MappedZipArchive::Get() const
{
	return archive;
}

//------------------------------------------------------------------------------
bool MappedZipArchive::Close(std::string& error)
{
	if (!archive) return true;

	if (zip_close(archive) == -1) {
		error = zip_strerror(archive);
		return false;
	}

	archive = nullptr;
	return true;
}

//------------------------------------------------------------------------------
bool MappedZipArchive::IsValid() const
{
	return archive != nullptr;
}

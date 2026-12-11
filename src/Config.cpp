#include "Config.hpp"

#include <iostream>
#include <limits>
#include <string>
#include <vector>

#include <libecap/common/area.h>
#include <libecap/common/errors.h>
#include <libecap/common/name.h>

using namespace ExifAdapter;

static Config* config = nullptr;

static const char* TMP_FILENAME_FORMAT = "/tmp/exif-ecap-XXXXXX";
static std::uint64_t MEMORY_FILESIZE_LIMIT = 512 * 1024;

//------------------------------------------------------------------------------
namespace {
	std::vector<std::string> split(const std::string& value, char delim)
	{
		std::vector<std::string> result;
		std::string::size_type begin = 0;

		while (begin < value.size()) {
			const std::string::size_type end = value.find(delim, begin);

			if (end == std::string::npos) {
				result.emplace_back(value.substr(begin));
				break;
			}

			result.emplace_back(value.substr(begin, end - begin));
			begin = end + 1;
		}

		return result;
	}
}

//------------------------------------------------------------------------------
Config* Config::GetConfig()
{
	if (!config) config = new Config();

	return config;
}

//------------------------------------------------------------------------------
Config::Config() : tmp_filename_format(TMP_FILENAME_FORMAT),
	memory_filesize_limit(MEMORY_FILESIZE_LIMIT), worker_count(0) {}

//------------------------------------------------------------------------------
void Config::visit(
	const libecap::Name& name,
	const libecap::Area& area_value)
{
	const std::string value = area_value.toString();

	if (name == "tmp_filename_format")
		SetTemporaryFilenameFormat(value);
	else if (name == "memory_filesize_limit")
		SetMemoryFilesizeLimit(value);
	else if (name == "workers")
		SetWorkerCount(value);
	else if (name == "exclude_types") {
		std::vector<std::string> types;
		excluded_types = split(value, ';');
	} else if (name.assignedHostId()) {}
	else {
		throw libecap::TextException(
			"EXIF-eCAP: unsupported adapter configuration parameter: " +
			name.image());
	}
}

//------------------------------------------------------------------------------
std::string Config::GetTemporaryFilenameFormat()
{
	return tmp_filename_format;
}

//------------------------------------------------------------------------------
std::uint64_t Config::GetMemoryFilesizeLimit()
{
	return memory_filesize_limit;
}

//------------------------------------------------------------------------------
std::size_t Config::GetWorkerCount() const
{
	return worker_count;
}

//------------------------------------------------------------------------------
const std::vector<std::string>& Config::GetExcludedTypes() const
{
	return excluded_types;
}

//------------------------------------------------------------------------------
void Config::SetTemporaryFilenameFormat(const std::string& value)
{
	if (value.empty() || value == "default")
		tmp_filename_format = TMP_FILENAME_FORMAT;
	else if (value.rfind("XXXXXX") != value.size() - 6)
		tmp_filename_format = value + "XXXXXX";
	else tmp_filename_format = value;
}

//------------------------------------------------------------------------------
void Config::SetMemoryFilesizeLimit(const std::string& value)
{
	if (value.empty())
		throw libecap::TextException("EXIF-eCAP: invalid memory_filesize_limit value");

	std::uint64_t limit = 0;

	for (const char c : value) {
		if (c < '0' || c > '9')
			throw libecap::TextException("EXIF-eCAP: invalid memory_filesize_limit value");

		const std::uint64_t digit = static_cast<std::uint64_t>(c - '0');

		if (limit > (UINT64_MAX - digit) / 10)
			throw libecap::TextException("EXIF-eCAP: invalid memory_filesize_limit value");

		limit = limit * 10 + digit;
	}

	memory_filesize_limit = limit;
}

//------------------------------------------------------------------------------
void Config::SetWorkerCount(const std::string& value)
{
	if (value.empty())
		throw libecap::TextException("EXIF-eCAP: invalid workers value");

	std::size_t parsed_worker_count = 0;

	for (const char c : value) {
		if (c < '0' || c > '9')
			throw libecap::TextException("EXIF-eCAP: invalid workers value");

		const std::size_t digit = static_cast<std::size_t>(c - '0');

		if (parsed_worker_count > (std::numeric_limits<std::size_t>::max() - digit) / 10)
			throw libecap::TextException("EXIF-eCAP: invalid workers value");

		parsed_worker_count = parsed_worker_count * 10 + digit;
	}

	if (parsed_worker_count == 0 || parsed_worker_count > max_worker_count)
		throw libecap::TextException("EXIF-eCAP: workers must be between 1 and " +
			std::to_string(max_worker_count));

	worker_count = parsed_worker_count;
}

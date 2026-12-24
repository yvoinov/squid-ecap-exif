#ifndef EXIF_ADAPTER_METADATA_FILTER_HPP
#define EXIF_ADAPTER_METADATA_FILTER_HPP

#include <cstddef>
#include <cstdint>
#include <mutex>
#include <string>
#include <vector>

#include <libecap/common/area.h>

namespace ExifAdapter {

class MetadataFilter {
public:

	virtual ~MetadataFilter() {};

	virtual bool ProcessFile(const std::string& path, std::string& error) = 0;

	// can realloc buffer
	virtual bool ProcessMemory(std::uint8_t** buffer, libecap::size_type* size,
		std::string& error) = 0;

	virtual bool IsMimeTypeSupported(const std::string& mime_type) const;

	// returns number of enabled types
	std::size_t DisableMimeTypes(const std::vector<std::string>& mime_types);

	virtual bool CanProcess(const std::string& path) const = 0;
	virtual bool CanProcess(std::uint8_t* buffer, libecap::size_type size) const = 0;

	virtual bool SupportsInMemoryProcessing() const = 0;

	// Factory-managed filters are shared; serialize calls into each filter instance.
	bool ProcessFileThreadSafe(const std::string& path, std::string& error)
	{
		std::lock_guard<std::mutex> lock(process_mutex);
		return ProcessFile(path, error);
	}

	bool ProcessMemoryThreadSafe(std::uint8_t** buffer,
		libecap::size_type* size, std::string& error)
	{
		std::lock_guard<std::mutex> lock(process_mutex);
		return ProcessMemory(buffer, size, error);
	}

	bool CanProcessFileThreadSafe(const std::string& path) const
	{
		std::lock_guard<std::mutex> lock(process_mutex);
		return CanProcess(path);
	}

	bool CanProcessMemoryThreadSafe(std::uint8_t* buffer, libecap::size_type size) const
	{
		std::lock_guard<std::mutex> lock(process_mutex);
		return CanProcess(buffer, size);
	}

protected:
	std::vector<std::string> mime_types;

private:
	mutable std::mutex process_mutex;
};

}

#endif

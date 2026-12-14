#ifndef EXIF_ADAPTER_METADATA_FILTER_HPP
#define EXIF_ADAPTER_METADATA_FILTER_HPP

#include <stdexcept>
#include <cstdint>
#include <mutex>
#include <string>
#include <vector>

#include <libecap/common/area.h>

namespace ExifAdapter {

class MetadataFilter {
public:
	class Exception : public std::exception {
	public:
		Exception(const std::string& msg) : msg(msg) {}
		virtual ~Exception() throw() {};

		const char* what() const throw()
		{
			return msg.c_str();
		}

	private:
		std::string msg;
	};

	virtual ~MetadataFilter() {};

	// throws Exception
	virtual void ProcessFile(const std::string& path) = 0;

	// can realloc buffer
	// throws Exception
	virtual void ProcessMemory(std::uint8_t** buffer, libecap::size_type* size) = 0;

	virtual bool IsMimeTypeSupported(const std::string& mime_type) const;

	// returns number of enabled types
	std::size_t DisableMimeTypes(const std::vector<std::string>& mime_types);

	virtual bool CanProcess(const std::string& path) const = 0;
	virtual bool CanProcess(std::uint8_t* buffer, libecap::size_type size) const = 0;

	virtual bool SupportsInMemoryProcessing() const = 0;

	// Factory-managed filters are shared; serialize calls into each filter instance.
	void ProcessFileThreadSafe(const std::string& path)
	{
		std::lock_guard<std::mutex> lock(process_mutex);
		ProcessFile(path);
	}

	void ProcessMemoryThreadSafe(std::uint8_t** buffer, libecap::size_type* size)
	{
		std::lock_guard<std::mutex> lock(process_mutex);
		ProcessMemory(buffer, size);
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

#ifndef EXIF_ADAPTER_CONFIG_HPP
#define EXIF_ADAPTER_CONFIG_HPP

#include <cstddef>
#include <cstdint>
#include <string>
#include <vector>

#include <libecap/common/named_values.h>

namespace ExifAdapter {

class Config : public libecap::NamedValueVisitor {
public:
	static Config* GetConfig();

	Config(const Config&) = default;
	Config& operator=(const Config&) = default;
	void Swap(Config& other);

	void visit(
		const libecap::Name& name,
		const libecap::Area& value);

	std::string GetTemporaryFilenameFormat();
	std::uint64_t GetMemoryFilesizeLimit();
	std::size_t GetWorkerCount() const;
	const std::vector<std::string>& GetExcludedTypes() const;
	const std::string& GetError() const;

private:
	Config();

	void SetTemporaryFilenameFormat(const std::string& value);
	bool SetMemoryFilesizeLimit(const std::string& value);
	bool SetWorkerCount(const std::string& value);

	std::string tmp_filename_format;
	std::uint64_t memory_filesize_limit;
	std::size_t worker_count;
	std::vector<std::string> excluded_types;
	std::string error;
};

}

#endif

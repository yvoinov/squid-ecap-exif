#ifndef __CONFIG_HPP__
#define __CONFIG_HPP__

#include <cstddef>
#include <cstdint>
#include <string>
#include <vector>

#include <libecap/common/named_values.h>

namespace ExifAdapter {

extern const std::size_t max_worker_count;

class Config : public libecap::NamedValueVisitor {
public:
	static Config* GetConfig();

	void visit(
		const libecap::Name& name,
		const libecap::Area& value);

	std::string GetTemporaryFilenameFormat();
	std::uint64_t GetMemoryFilesizeLimit();
	std::size_t GetWorkerCount() const;
	const std::vector<std::string>& GetExcludedTypes() const;

private:
	Config();

	void SetTemporaryFilenameFormat(const std::string& value);
	void SetMemoryFilesizeLimit(const std::string& value);
	void SetWorkerCount(const std::string& value);

	std::string tmp_filename_format;
	std::uint64_t memory_filesize_limit;
	std::size_t worker_count;
	std::vector<std::string> excluded_types;
};

}

#endif

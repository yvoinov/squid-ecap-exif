#ifndef EXIF_ADAPTER_CONTENT_FILE_IO_HPP
#define EXIF_ADAPTER_CONTENT_FILE_IO_HPP

#include <cstddef>
#include <cstdint>
#include <string>

#include "ContentIO.hpp"

namespace ExifAdapter {

class ContentFileIO : public ContentIO {
public:
	static libecap::shared_ptr<ContentFileIO> FromTemporaryFile();

	~ContentFileIO() override;

	libecap::size_type Write(const libecap::Area& data) override;
	void Shift(libecap::size_type bytes) override;
	void ResetOffset() override;
	libecap::Area Read(libecap::size_type offset, libecap::size_type size) override;
	FilterResult ApplyFilter(const libecap::shared_ptr<MetadataFilter>& filter,
		std::string& error) override;
	std::uint64_t GetLength() const override;
	bool HasError(std::string& error) const override;

private:
	ContentFileIO(int fd, const std::string& filename);

	bool OpenFile(std::string& error);
	void CloseFile();
	void RemoveFile();

	int fd;
	libecap::size_type offset;
	std::uint64_t file_size;
	std::uint64_t mapped_offset;
	std::size_t mapped_size;
	std::size_t window_size;
	std::uint64_t last_read_end;
	bool has_last_read;
	char* mapped_start;
	libecap::shared_ptr<libecap::AreaDetails> current_mapping;
	std::string filename;
	std::string read_error;
};

}

#endif

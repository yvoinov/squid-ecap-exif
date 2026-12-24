#ifndef EXIF_ADAPTER_MAPPED_TAGLIB_STREAM_HPP
#define EXIF_ADAPTER_MAPPED_TAGLIB_STREAM_HPP

#include <cstddef>
#include <string>

#include <taglib/tiostream.h>

namespace ExifAdapter {

class MappedTagLibStream : public TagLib::IOStream {
public:
	MappedTagLibStream(const std::string& path, bool read_only);
	~MappedTagLibStream() override;

	TagLib::FileName name() const override;
	TagLib::ByteVector readBlock(std::size_t length) override;
	void writeBlock(const TagLib::ByteVector& data) override;
	void insert(const TagLib::ByteVector& data, unsigned long start = 0,
		unsigned long replace = 0) override;
	void removeBlock(unsigned long start = 0,
		unsigned long length = 0) override;
	bool readOnly() const override;
	bool isOpen() const override;
	void seek(long offset, Position position = Beginning) override;
	void clear() override;
	bool Flush();
	long tell() const override;
	long length() override;
	void truncate(long length) override;
	bool HasError(std::string& error) const;

private:
	bool Map();
	void Unmap();
	bool Resize(std::size_t new_size);
	bool Insert(const char* data, std::size_t data_size,
		std::size_t start, std::size_t replace);
	void SetError(const std::string& message) const;

	std::string path;
	int fd;
	bool read_only;
	void* mapping;
	std::size_t size;
	std::size_t position;
	mutable std::string error;
};

}

#endif

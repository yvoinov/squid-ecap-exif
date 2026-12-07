#ifndef EXIF_ADAPTER_MAPPED_TAGLIB_STREAM_HPP
#define EXIF_ADAPTER_MAPPED_TAGLIB_STREAM_HPP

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
	void Flush();
	long tell() const override;
	long length() override;
	void truncate(long length) override;

private:
	void Map();
	void Unmap();
	void Resize(std::size_t new_size);
	void Insert(const char* data, std::size_t data_size,
		std::size_t start, std::size_t replace);

	std::string path;
	int fd;
	bool read_only;
	void* mapping;
	std::size_t size;
	std::size_t position;
};

}

#endif

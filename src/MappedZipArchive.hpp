#ifndef EXIF_ADAPTER_MAPPED_ZIP_ARCHIVE_HPP
#define EXIF_ADAPTER_MAPPED_ZIP_ARCHIVE_HPP

#include <string>

#include <zip.h>

namespace ExifAdapter {

class MappedZipArchive {
public:
	MappedZipArchive(const std::string& path, int flags, std::string& error);
	~MappedZipArchive();

	zip_t* Get() const;
	bool Close(std::string& error);
	bool IsValid() const;

private:
	MappedZipArchive(const MappedZipArchive&) = delete;
	MappedZipArchive& operator=(const MappedZipArchive&) = delete;

	zip_t* archive;
};

}

#endif

#include "Mp3MetadataFilter.hpp"

#include "MappedTagLibStream.hpp"

#include <taglib/mpegfile.h>

#include "Log.hpp"

using namespace ExifAdapter;

//------------------------------------------------------------------------------
Mp3MetadataFilter::Mp3MetadataFilter() {
	mime_types.push_back("audio/mpeg");
}

//------------------------------------------------------------------------------
Mp3MetadataFilter::~Mp3MetadataFilter() {}

//------------------------------------------------------------------------------
void Mp3MetadataFilter::ProcessFile(const std::string& path)
{
	Log(libecap::flXaction | libecap::ilDebug)
		<< "applying filter to mp3 file";

	if (!CanProcess(path))
		throw MetadataFilter::Exception("Not a MP3 file");

	try {
		TagLib::MPEG::File file(path.c_str(), false);
		if (!file.isValid())
			throw MetadataFilter::Exception("Failed to read file");

		if (!file.strip())
			throw MetadataFilter::Exception("Failed to strip tags");
	} catch (const MetadataFilter::Exception&) {
		throw;
	} catch (const std::exception& error) {
		throw MetadataFilter::Exception(error.what());
	}
}

//------------------------------------------------------------------------------
void Mp3MetadataFilter::ProcessMemory(std::uint8_t** buffer, libecap::size_type* size)
{
	static_cast<void>(buffer);
	static_cast<void>(size);
	throw MetadataFilter::Exception("filter can't process in memory");
}

//------------------------------------------------------------------------------
bool Mp3MetadataFilter::CanProcess(const std::string& path) const
{
	try {
		MappedTagLibStream stream(path, true);
		const TagLib::ByteVector header = stream.readBlock(3);
		if (header.size() == 3 &&
			header[0] == 'I' && header[1] == 'D' && header[2] == '3')
			return true;

		if (header.size() == 3 &&
			static_cast<unsigned char>(header[0]) == 0xFF &&
			(static_cast<unsigned char>(header[1]) & 0xF0) == 0xF0) {
			stream.seek(-128, TagLib::IOStream::End);
			const TagLib::ByteVector footer = stream.readBlock(3);
			if (footer.size() == 3 && footer[0] == 'T' &&
				footer[1] == 'A' && footer[2] == 'G')
				return true;
		}

		if (stream.length() < 32)
			return false;

		stream.seek(-32, TagLib::IOStream::End);
		TagLib::ByteVector ape_footer = stream.readBlock(8);
		if (ape_footer.size() == 8 && ape_footer == "APETAGEX")
			return true;

		stream.seek(-128, TagLib::IOStream::End);
		const TagLib::ByteVector id3v1_footer = stream.readBlock(3);
		if (id3v1_footer.size() != 3 || id3v1_footer != "TAG")
			return false;

		// APEv2 may be placed immediately before an ID3v1 tag.
		stream.seek(-160, TagLib::IOStream::End);
		ape_footer = stream.readBlock(8);
		return ape_footer.size() == 8 && ape_footer == "APETAGEX";
	} catch (const std::exception&) {
		return false;
	}

	return false;
}

//------------------------------------------------------------------------------
bool Mp3MetadataFilter::CanProcess(std::uint8_t* buffer, libecap::size_type size) const
{
	static_cast<void>(buffer);
	static_cast<void>(size);
	return false;
}

//------------------------------------------------------------------------------
bool Mp3MetadataFilter::SupportsInMemoryProcessing() const
{
	return false;
}

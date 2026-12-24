#include "Mp3MetadataFilter.hpp"

#include "MappedTagLibStream.hpp"

#include <taglib/mpegfile.h>
#include <exception>

#include "Log.hpp"

using namespace ExifAdapter;

//------------------------------------------------------------------------------
Mp3MetadataFilter::Mp3MetadataFilter() {
	mime_types.push_back("audio/mpeg");
}

//------------------------------------------------------------------------------
Mp3MetadataFilter::~Mp3MetadataFilter() {}

//------------------------------------------------------------------------------
bool Mp3MetadataFilter::ProcessFile(const std::string& path, std::string& error)
{
	Log(libecap::flXaction | libecap::ilDebug)
		<< "applying filter to mp3 file";

	if (!CanProcess(path)) {
		error = "Not a MP3 file";
		return false;
	}

	try {
		TagLib::MPEG::File file(path.c_str(), false);
		if (!file.isValid()) {
			error = "Failed to read file";
			return false;
		}

		if (!file.strip()) {
			error = "Failed to strip tags";
			return false;
		}
	} catch (const std::exception& exception) {
		error = exception.what();
		return false;
	} catch (...) {
		error = "unknown TagLib error while processing MP3 file";
		return false;
	}

	return true;
}

//------------------------------------------------------------------------------
bool Mp3MetadataFilter::ProcessMemory(std::uint8_t**, libecap::size_type*, std::string& error)
{
	error = "filter cannot process in memory";
	return false;
}

//------------------------------------------------------------------------------
bool Mp3MetadataFilter::CanProcess(const std::string& path) const
{
	try {
		MappedTagLibStream stream(path, true);
		if (!stream.isOpen()) return false;
		std::string error;
		const TagLib::ByteVector header = stream.readBlock(3);
		if (stream.HasError(error)) return false;
		if (header.size() == 3 &&
			header[0] == 'I' && header[1] == 'D' && header[2] == '3')
			return true;

		if (header.size() == 3 &&
			static_cast<unsigned char>(header[0]) == 0xFF &&
			(static_cast<unsigned char>(header[1]) & 0xF0) == 0xF0) {
			stream.seek(-128, TagLib::IOStream::End);
			const TagLib::ByteVector footer = stream.readBlock(3);
			if (stream.HasError(error)) return false;
			if (footer.size() == 3 && footer[0] == 'T' &&
				footer[1] == 'A' && footer[2] == 'G')
				return true;
		}

		if (stream.length() < 32 ||
			stream.HasError(error)) return false;

		stream.seek(-32, TagLib::IOStream::End);
		TagLib::ByteVector ape_footer = stream.readBlock(8);
		if (stream.HasError(error)) return false;
		if (ape_footer.size() == 8 && ape_footer == "APETAGEX")
			return true;

		stream.seek(-128, TagLib::IOStream::End);
		const TagLib::ByteVector id3v1_footer = stream.readBlock(3);
		if (stream.HasError(error) || id3v1_footer.size() != 3 ||
			id3v1_footer != "TAG")
			return false;

		// APEv2 may be placed immediately before an ID3v1 tag.
		stream.seek(-160, TagLib::IOStream::End);
		ape_footer = stream.readBlock(8);
		return !stream.HasError(error) &&
			ape_footer.size() == 8 && ape_footer == "APETAGEX";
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

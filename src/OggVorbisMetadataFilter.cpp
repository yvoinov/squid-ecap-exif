#include "OggVorbisMetadataFilter.hpp"

#include "MappedTagLibStream.hpp"

#include <taglib/vorbisfile.h>
#include <exception>

#include "Log.hpp"

using namespace ExifAdapter;

//------------------------------------------------------------------------------
OggVorbisMetadataFilter::OggVorbisMetadataFilter() {
	mime_types.push_back("audio/ogg");
}

//------------------------------------------------------------------------------
OggVorbisMetadataFilter::~OggVorbisMetadataFilter() {}

//------------------------------------------------------------------------------
bool OggVorbisMetadataFilter::ProcessFile(const std::string& path, std::string& error)
{
	Log(libecap::flXaction | libecap::ilDebug)
		<< "applying filter to ogg file";

	if (!CanProcess(path)) {
		error = "Not a OGG file";
		return false;
	}

	try {
		MappedTagLibStream stream(path, false);
		if (!stream.isOpen() || stream.HasError(error)) return false;
		{
			TagLib::Ogg::Vorbis::File file(&stream);
			if (!file.isValid()) {
				error = "Failed to read file";
				return false;
			}

			TagLib::Ogg::XiphComment* tag = file.tag();
			if (!tag) {
				error = "Failed to read tag";
				return false;
			}

			tag->removeAllFields();

			if (!file.save()) {
				error = "Failed to save file";
				return false;
			}
		}
		if (stream.HasError(error) || !stream.Flush()) {
			if (error.empty()) stream.HasError(error);
			return false;
		}
	} catch (const std::exception& exception) {
		error = exception.what();
		return false;
	} catch (...) {
		error = "unknown TagLib error while processing OGG file";
		return false;
	}

	return true;
}

//------------------------------------------------------------------------------
bool OggVorbisMetadataFilter::ProcessMemory(std::uint8_t**, libecap::size_type*, std::string& error)
{
	error = "filter cannot process in memory";
	return false;
}

//------------------------------------------------------------------------------
bool OggVorbisMetadataFilter::CanProcess(const std::string& path) const
{
	try {
		MappedTagLibStream stream(path, true);
		if (!stream.isOpen()) return false;
		TagLib::Ogg::Vorbis::File file(&stream, false);
		if (!file.isValid()) return false;

		const TagLib::Ogg::XiphComment* tag = file.tag();
		std::string error;
		return !stream.HasError(error) && tag && !tag->isEmpty();
	} catch (const std::exception&) {
		return false;
	}
}

//------------------------------------------------------------------------------
bool OggVorbisMetadataFilter::CanProcess(std::uint8_t* buffer, libecap::size_type size) const
{
	static_cast<void>(buffer);
	static_cast<void>(size);
	return false;
}

//------------------------------------------------------------------------------
bool OggVorbisMetadataFilter::SupportsInMemoryProcessing() const
{
	return false;
}

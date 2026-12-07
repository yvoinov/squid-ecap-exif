#include "OggVorbisMetadataFilter.hpp"

#include "MappedTagLibStream.hpp"

#include <taglib/vorbisfile.h>

#include "Log.hpp"

using namespace ExifAdapter;

//------------------------------------------------------------------------------
OggVorbisMetadataFilter::OggVorbisMetadataFilter() {
	mime_types.push_back("audio/ogg");
}

//------------------------------------------------------------------------------
OggVorbisMetadataFilter::~OggVorbisMetadataFilter() {}

//------------------------------------------------------------------------------
void OggVorbisMetadataFilter::ProcessFile(const std::string& path)
{
	Log(libecap::flXaction | libecap::ilDebug)
		<< "applying filter to ogg file";

	if (!CanProcess(path))
		throw MetadataFilter::Exception("Not a OGG file");

	try {
		MappedTagLibStream stream(path, false);
		{
			TagLib::Ogg::Vorbis::File file(&stream);
			if (!file.isValid())
				throw MetadataFilter::Exception("Failed to read file");

			TagLib::Ogg::XiphComment* tag = file.tag();
			if (!tag)
				throw MetadataFilter::Exception("Failed to read tag");

			tag->removeAllFields();

			if (!file.save())
				throw MetadataFilter::Exception("Failed to save file");
		}
		stream.Flush();
	} catch (const MetadataFilter::Exception&) {
		throw;
	} catch (const std::exception& error) {
		throw MetadataFilter::Exception(error.what());
	}
}

//------------------------------------------------------------------------------
void OggVorbisMetadataFilter::ProcessMemory(std::uint8_t** buffer, libecap::size_type* size)
{
	static_cast<void>(buffer);
	static_cast<void>(size);
	throw MetadataFilter::Exception("filter can't process in memory");
}

//------------------------------------------------------------------------------
bool OggVorbisMetadataFilter::CanProcess(const std::string& path) const
{
	try {
		MappedTagLibStream stream(path, true);
		TagLib::Ogg::Vorbis::File file(&stream, false);
		if (!file.isValid()) return false;

		const TagLib::Ogg::XiphComment* tag = file.tag();
		return tag && !tag->isEmpty();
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

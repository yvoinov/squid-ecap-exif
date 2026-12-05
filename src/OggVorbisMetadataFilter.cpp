#include "OggVorbisMetadataFilter.hpp"

#include <taglib/vorbisfile.h>

#include "Log.hpp"

using namespace ExifAdapter;

//------------------------------------------------------------------------------
OggVorbisMetadataFilter::OggVorbisMetadataFilter()
{
	mime_types.push_back("audio/ogg");
}

//------------------------------------------------------------------------------
OggVorbisMetadataFilter::~OggVorbisMetadataFilter()
{
}

//------------------------------------------------------------------------------
void OggVorbisMetadataFilter::ProcessFile(const std::string& path)
{
	Log(libecap::flXaction | libecap::ilDebug)
		<< "applying filter to ogg file";

	if (!CanProcess(path))
		throw MetadataFilter::Exception("Not a OGG file");

	TagLib::Ogg::Vorbis::File file(path.c_str());
	if (!file.isValid())
		throw MetadataFilter::Exception("Failed to read file");

	TagLib::Ogg::XiphComment* tag = file.tag();
	if (!tag)
		throw MetadataFilter::Exception("Failed to read tag");

	tag->removeAllFields();

	if (!file.save())
		throw MetadataFilter::Exception("Failed to save file");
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
	TagLib::Ogg::Vorbis::File file(path.c_str());

	if (!file.isValid())
		return false;

	const TagLib::Ogg::XiphComment* tag = file.tag();

	return tag && !tag->isEmpty();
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

#include "ContentIOFactory.hpp"

#include <algorithm>
#include <cctype>

#include "Config.hpp"
#include "ContentFileIO.hpp"
#include "ContentMemoryIO.hpp"
#include "Log.hpp"
#include "MultipartContentIO.hpp"

using namespace ExifAdapter;

static std::string get_media_type(const std::string& value)
{
	const std::size_t end = value.find(';');
	std::string media_type = value.substr(0, end);
	const std::size_t begin = media_type.find_first_not_of(" \t");
	if (begin == std::string::npos) return {};

	media_type.erase(0, begin);
	const std::size_t last = media_type.find_last_not_of(" \t");
	media_type.erase(last + 1);
	std::transform(media_type.begin(), media_type.end(), media_type.begin(),
		[](unsigned char c) { return static_cast<char>(std::tolower(c)); });
	return media_type;
}

//------------------------------------------------------------------------------
static libecap::shared_ptr<ContentIO> GetContentIO(
	const std::string& content_type,
	bool store_in_memory,
	std::uint64_t content_length,
	libecap::size_type expected_size)
{
	try {
		libecap::shared_ptr<ContentIO> content_io;

		if (get_media_type(content_type) == "multipart/form-data") {
			libecap::shared_ptr<MultipartContentIO> multipart(
				new MultipartContentIO(content_type, content_length,
					store_in_memory && content_length != 0));
			if (multipart->IsValid()) content_io = multipart;
		} else if (store_in_memory) {
			Log(libecap::flXaction | libecap::ilDebug) << "store in memory";
			content_io.reset(new ContentMemoryIO(expected_size));
		} else {
			Log(libecap::flXaction | libecap::ilDebug) << "store on disk";
			content_io = ContentFileIO::FromTemporaryFile();
		}

		return content_io;
	} catch (...) {
		Log(libecap::flXaction | libecap::ilNormal)
			<< "failed to create content storage; bypassing adaptation";
		return libecap::shared_ptr<ContentIO>();
	}
}

//------------------------------------------------------------------------------
libecap::shared_ptr<ContentIO> ContentIOFactory::CreateContentIO(
	const std::string& content_type)
{
	return GetContentIO(content_type, false, 0, 0);
}

//------------------------------------------------------------------------------
libecap::shared_ptr<ContentIO> ContentIOFactory::CreateContentIO(
	const std::string& content_type,
	std::uint64_t content_length,
	bool can_be_stored_in_memory)
{
	return CreateContentIO(content_type, content_length,
		can_be_stored_in_memory,
		static_cast<libecap::size_type>(content_length));
}

//------------------------------------------------------------------------------
libecap::shared_ptr<ContentIO> ContentIOFactory::CreateContentIO(
	const std::string& content_type,
	std::uint64_t content_length,
	bool can_be_stored_in_memory,
	libecap::size_type expected_size)
{
	Config* config = Config::GetConfig();
	std::uint64_t memory_store_limit = config->GetMemoryFilesizeLimit();

	if (can_be_stored_in_memory && content_length > memory_store_limit)
		can_be_stored_in_memory = false;

	return GetContentIO(content_type, can_be_stored_in_memory,
		content_length, expected_size);
}

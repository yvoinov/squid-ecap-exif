#include "Xaction.hpp"
#include "MultipartContentIO.hpp"

#include <algorithm>
#include <exception>
#include <cstdint>
#include <limits>
#include <string>

#ifdef MEASURE_EXECUTION_TIME
#include <time.h>
#endif

#include <libecap/common/errors.h>
#include <libecap/common/header.h>
#include <libecap/common/message.h>
#include <libecap/common/name.h>
#include <libecap/common/names.h>
#include <libecap/host/xaction.h>

#include "Constants.hpp"
#include "ContentIOFactory.hpp"
#include "Log.hpp"
#include "MetadataFilterFactory.hpp"
#include "Service.hpp"

using namespace ExifAdapter;

namespace {

#ifdef MEASURE_EXECUTION_TIME
std::uint64_t GetCurrentTime()
{
	timespec tp = {};
	::clock_gettime(CLOCK_MONOTONIC, &tp);

	return static_cast<std::uint64_t>(tp.tv_sec) * 1000000000ULL +
		static_cast<std::uint64_t>(tp.tv_nsec);
}
#endif

bool ParseContentLength(const libecap::Area& value, std::uint64_t& length)
{
	if (!value.start || value.size == 0) return false;

	const char* position = value.start;
	const char* const end = position + value.size;

	while (position != end &&
		(*position == ' ' || *position == '\t'))
		++position;

	if (position == end) return false;

	std::uint64_t parsed_length = 0;
	const std::uint64_t max_length = std::numeric_limits<std::uint64_t>::max();

	bool has_digits = false;

	while (position != end &&
		*position >= '0' && *position <= '9') {
		const std::uint64_t digit = static_cast<std::uint64_t>(*position - '0');

		if (parsed_length > (max_length - digit) / 10) return false;

		parsed_length = parsed_length * 10 + digit;
		++position;
		has_digits = true;
	}

	while (position != end &&
		(*position == ' ' || *position == '\t'))
		++position;

	if (!has_digits || position != end) return false;

	length = parsed_length;
	return true;
}

} // namespace

//------------------------------------------------------------------------------
Xaction::Xaction(Service* aService, libecap::host::Xaction* x)
	: service(aService)
	, hostx(x)
	, receivingVb(OpState::opUndecided)
	, sendingAb(OpState::opUndecided)
	, vb_offset(0)
	, vb_at_end(false)
	, stopped(false)
	, processing_failed(false)
	, content_length(0)
#ifdef MEASURE_EXECUTION_TIME
	, start_time(0)
	, first_data_received_time(0)
	, all_data_received_time(0)
	, data_processed_time(0)
#endif
{
	Log(libecap::flXaction | libecap::ilDebug) << "Xaction";
}

//------------------------------------------------------------------------------
void Xaction::setSelf(const libecap::shared_ptr<Xaction>& aSelf)
{
	self = aSelf;
}

//------------------------------------------------------------------------------
// This method runs on a worker thread and must not call the eCAP host API.
void Xaction::process()
{
	bool failed = false;
	std::string error;
	std::uint64_t length = 0;

	try {
		const ContentIO::FilterResult result = content->ApplyFilter(filter, error);
		failed = result != ContentIO::FilterResult::Success;
	} catch (const std::exception& e) {
		failed = true;
		error = e.what();
	} catch (...) {
		failed = true;
		error = "unknown exception while processing content";
	}

	if (!failed) {
		try {
			length = content->GetLength();
		} catch (const std::exception& e) {
			failed = true;
			error = e.what();
		} catch (...) {
			failed = true;
			error = "unknown exception while getting processed content length";
		}
	}

	std::lock_guard<std::mutex> lock(result_mutex);
	processing_failed = failed;
	filter_error.swap(error);
	content_length = length;
#ifdef MEASURE_EXECUTION_TIME
	data_processed_time = GetCurrentTime();
#endif
}

//------------------------------------------------------------------------------
void Xaction::resumeHost()
{
	if (!stopped && hostx) hostx->resume();
}

//------------------------------------------------------------------------------
Xaction::~Xaction() {
	Log(libecap::flXaction | libecap::ilDebug) << "~Xaction";

	if (libecap::host::Xaction* x = hostx) {
		hostx = nullptr;
		if (!Log::IsWorkerThread())
			x->adaptationAborted();
	}
}

//------------------------------------------------------------------------------
const libecap::Area Xaction::option(const libecap::Name&) const
{
	Log(libecap::flXaction | libecap::ilDebug) << "option";

	return libecap::Area();
}

//------------------------------------------------------------------------------
void Xaction::visitEachOption(libecap::NamedValueVisitor&) const
{
	Log(libecap::flXaction | libecap::ilDebug) << "visitEachOption";
}

//------------------------------------------------------------------------------
void Xaction::start()
{
	Log(libecap::flXaction | libecap::ilDebug) << "start";

#ifdef MEASURE_EXECUTION_TIME
	start_time = GetCurrentTime();
#endif

	Must(hostx);

	bool should_process = false;
	try {
		const std::string content_type = getContentType();
		filter = MetadataFilterFactory::CreateFilter(content_type);

		if (!filter)
			Log(libecap::flXaction | libecap::ilDebug)
				<< "can't create filter for type " << content_type;

		should_process = shouldProcess(content_type) &&
			createAdaptedContentIo(content_type);
	} catch (const std::exception& exception) {
		Log(libecap::flXaction | libecap::ilNormal)
			<< "failed to initialize content adaptation: " << exception.what();
	} catch (...) {
		Log(libecap::flXaction | libecap::ilNormal)
			<< "failed to initialize content adaptation";
	}

	if (!should_process) {
		libecap::host::Xaction* x = hostx;
		hostx = nullptr;
		x->useVirgin();
		return;
	}

	receivingVb = OpState::opOn;
	hostx->vbMake();
}

//------------------------------------------------------------------------------
void Xaction::stop()
{
	Log(libecap::flXaction | libecap::ilDebug) << "stop";

	stopped = true;
	hostx = nullptr;

#ifdef MEASURE_EXECUTION_TIME
	const std::uint64_t stop_time = GetCurrentTime();
	std::uint64_t processed_time = 0;
	{
		std::lock_guard<std::mutex> lock(result_mutex);
		processed_time = data_processed_time;
	}

	const std::uint64_t first_data_time =
		first_data_received_time != 0 ?
			first_data_received_time - start_time : 0;

	const std::uint64_t receive_time =
		first_data_received_time != 0 &&
		all_data_received_time != 0 ?
			all_data_received_time - first_data_received_time : 0;

	const std::uint64_t process_time =
		all_data_received_time != 0 &&
		processed_time != 0 ?
			processed_time - all_data_received_time : 0;

	const std::uint64_t send_time =
		processed_time != 0 ?
			stop_time - processed_time : 0;

	Log(libecap::flXaction | libecap::ilDebug)
		<< "EXIF-eCAP: Xaction execution time: "
		<< stop_time - start_time
		<< " first data: " << first_data_time
		<< " all_data: " << receive_time
		<< " data_processed_time: " << process_time
		<< " send_data: " << send_time;
#endif
}

//------------------------------------------------------------------------------
void Xaction::resume()
{
	if (stopped) return;

	Must(hostx);

	bool failed = false;
	std::string error;
	std::uint64_t length = 0;
	{
		std::lock_guard<std::mutex> lock(result_mutex);
		failed = processing_failed;
		error = filter_error;
		length = content_length;
	}

	if (!error.empty())
		Log(libecap::flXaction | libecap::ilDebug)
			<< "metadata filter processing result: " << error;

	if (failed) {
		libecap::host::Xaction* x = hostx;
		hostx = nullptr;
		x->adaptationAborted();
		return;
	}

	libecap::shared_ptr<libecap::Message> adapted =	hostx->virgin().clone();

	Must(adapted != 0);

	adapted->header().removeAny(libecap::headerContentLength);

	const libecap::Header::Value length_value =
		libecap::Area::FromTempString(std::to_string(length));

	adapted->header().add(libecap::headerContentLength, length_value);
	hostx->useAdapted(adapted);
}

//------------------------------------------------------------------------------
void Xaction::abDiscard()
{
	Log(libecap::flXaction | libecap::ilDebug) << "abDiscard";

	if (sendingAb != OpState::opUndecided) return;

	sendingAb = OpState::opNever;
	stopVb();
}

//------------------------------------------------------------------------------
void Xaction::abMake()
{
	Log(libecap::flXaction | libecap::ilDebug) << "abMake";

	if (sendingAb != OpState::opUndecided) return;

	Must(hostx);
	Must(content);

	sendingAb = OpState::opOn;

	content->ResetOffset();

	hostx->noteAbContentAvailable();
	hostx->noteAbContentDone(vb_at_end);
}

//------------------------------------------------------------------------------
void Xaction::abMakeMore()
{
	Log(libecap::flXaction | libecap::ilDebug) << "abMakeMore";

	Must(receivingVb == OpState::opOn);
	Must(hostx);

	hostx->vbMakeMore();
}

//------------------------------------------------------------------------------
void Xaction::abStopMaking()
{
	Log(libecap::flXaction | libecap::ilDebug) << "abStopMaking";

	sendingAb = OpState::opComplete;
	stopVb();
}

//------------------------------------------------------------------------------
libecap::Area Xaction::abContent(libecap::size_type offset, libecap::size_type size)
{
	Log(libecap::flXaction | libecap::ilDebug)
		<< "abContent offset: " << offset
		<< " size: " << size;

	const libecap::size_type corrected_size = std::min(size, Constants::max_ab_content_size);
	libecap::Area area = content->Read(offset, corrected_size);
	std::string error;
	if (content->HasError(error)) {
		Log(libecap::flXaction | libecap::ilNormal)
			<< "failed to read adapted content: " << error;
		libecap::host::Xaction* x = hostx;
		hostx = nullptr;
		x->adaptationAborted();
		return libecap::Area();
	}
	return area;
}

//------------------------------------------------------------------------------
void Xaction::abContentShift(libecap::size_type size)
{
	Log(libecap::flXaction | libecap::ilDebug)
		<< "abContentShift bytes: " << size;

	content->Shift(size);
}

//------------------------------------------------------------------------------
void Xaction::noteVbContentDone(bool at_end)
{
	Log(libecap::flXaction | libecap::ilDebug)
		<< "noteVbContentDone at_end: " << at_end;

#ifdef MEASURE_EXECUTION_TIME
	all_data_received_time = GetCurrentTime();
#endif

	vb_at_end = at_end;
	receivingVb = OpState::opComplete;

	Must(hostx);
	hostx->vbStopMaking();

	if (vb_offset == 0) {
		hostx->useVirgin();
		return;
	}

	if (!content->IsComplete()) {
		Log(libecap::flXaction | libecap::ilNormal)
			<< "incomplete multipart body; bypassing adaptation";
		hostx->useVirgin();
		return;
	}

	if (!service->enqueue(self.lock())) hostx->useVirgin();
}

//------------------------------------------------------------------------------
void Xaction::noteVbContentAvailable()
{
	Log(libecap::flXaction | libecap::ilDebug)
		<< "noteVbContentAvailable";

	if (receivingVb != OpState::opOn) return;

	Must(hostx);

	const libecap::Area vb = hostx->vbContent(0, libecap::nsize);

	libecap::size_type written = 0;
	try {
		written = content->Write(vb);
	} catch (const std::exception& exception) {
		Log(libecap::flXaction | libecap::ilNormal)
			<< "failed to store request content: " << exception.what();
	} catch (...) {
		Log(libecap::flXaction | libecap::ilNormal)
			<< "failed to store request content";
	}

	if (written != vb.size) {
		Log(libecap::flXaction | libecap::ilNormal)
			<< "failed to store request content; aborting adaptation";
		libecap::host::Xaction* x = hostx;
		hostx = nullptr;
		receivingVb = OpState::opComplete;
		x->adaptationAborted();
		return;
	}

	vb_offset += written;
	hostx->vbContentShift(written);

#ifdef MEASURE_EXECUTION_TIME
	if (first_data_received_time == 0)
		first_data_received_time = GetCurrentTime();
#endif
}

//------------------------------------------------------------------------------
bool Xaction::shouldProcess(const std::string& content_type) const
{
	if (!hostx->virgin().body()) {
		Log(libecap::flXaction | libecap::ilDebug) << "no body";
		return false;
	}

	if (content_type.empty()) return false;

	if (!MetadataFilterFactory::IsMimeTypeSupported(content_type)) {
		Log(libecap::flXaction | libecap::ilDebug)
			<< "content type " << content_type
			<< " is not supported";
		return false;
	}

	Log(libecap::flXaction | libecap::ilDebug)
		<< "content type " << content_type
		<< " should be processed";

	return true;
}

//------------------------------------------------------------------------------
bool Xaction::createAdaptedContentIo(const std::string& content_type)
{
	Must(!content);
	Must(hostx);

	bool length_found = false;
	std::uint64_t length = 0;

	const libecap::Header& header = hostx->virgin().header();

	if (!header.hasAny(libecap::headerContentLength)) {
		Log(libecap::flXaction | libecap::ilDebug)
			<< "no content length";
	} else {
		const libecap::Area area = header.value(libecap::headerContentLength);

		if (ParseContentLength(area, length)) length_found = true;
		else Log(libecap::flXaction | libecap::ilDebug)
			<< "malformed content length";
	}

	if (length_found) {
		if (sizeof(libecap::size_type) < sizeof(length) &&
			length > std::numeric_limits<libecap::size_type>::max()) {
			Log(libecap::flXaction | libecap::ilNormal)
				<< "content length exceeds libecap::size_type; "
				<< "bypassing adaptation";
			return false;
		}

		const bool can_be_stored_in_memory =
			!filter || filter->SupportsInMemoryProcessing();

		content = ContentIOFactory::CreateContentIO(
			content_type, length, can_be_stored_in_memory);
	} else content = ContentIOFactory::CreateContentIO(content_type);

	if (!content) {
		Log(libecap::flXaction | libecap::ilNormal)
			<< "failed to create content storage; bypassing adaptation";
		return false;
	}
	return true;
}

//------------------------------------------------------------------------------
std::string Xaction::getContentType() const
{
	const libecap::Name content_type_header("Content-Type");

	const libecap::Header& header = hostx->virgin().header();

	if (!header.hasAny(content_type_header)) {
		Log(libecap::flXaction | libecap::ilDebug)
			<< "no content type";
		return {};
	}

	const libecap::Area type = header.value(content_type_header);

	return std::string(type.start, type.size);
}

//------------------------------------------------------------------------------
void Xaction::stopVb()
{
	if (receivingVb == OpState::opOn) {
		Must(hostx);

		receivingVb = OpState::opComplete;
		hostx->vbStopMaking();
	} else Must(receivingVb != OpState::opUndecided);
}

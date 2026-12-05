#include "Log.hpp"

#include <deque>
#include <mutex>
#include <string>

#include <libecap/common/registry.h>
#include <libecap/host/host.h>

using namespace ExifAdapter;

namespace {

struct PendingLogMessage {
	libecap::LogVerbosity verbosity;
	std::string message;

	PendingLogMessage(const libecap::LogVerbosity& aVerbosity, const std::string& aMessage)
		: verbosity(aVerbosity), message(aMessage) {}
};

// Worker threads must defer all host logging until the host event loop resumes.
thread_local bool c_worker_thread = false;
std::mutex c_pending_mutex;
std::deque<PendingLogMessage> c_pending_messages;

}

//------------------------------------------------------------------------------
Log::Log(const libecap::LogVerbosity& aVerbosity)
	: debug_stream(nullptr)
	, verbosity(aVerbosity)
	, worker_context(c_worker_thread)
	, discard(worker_context && aVerbosity.debugging())
{
	if (worker_context) {
		if (!discard)
			worker_stream << "EXIF-eCAP: ";
	} else {
		debug_stream = libecap::MyHost().openDebug(verbosity);
		if (debug_stream)
			*debug_stream << "EXIF-eCAP: ";
	}
}

//------------------------------------------------------------------------------
Log::~Log()
{
	if (worker_context) {
		if (!discard) {
			std::lock_guard<std::mutex> lock(c_pending_mutex);
			c_pending_messages.emplace_back(verbosity, worker_stream.str());
		}
	} else if (debug_stream) {
		libecap::MyHost().closeDebug(debug_stream);
	}
}

//------------------------------------------------------------------------------
void Log::SetWorkerThread(bool enabled)
{
	c_worker_thread = enabled;
}

//------------------------------------------------------------------------------
bool Log::IsWorkerThread()
{
	return c_worker_thread;
}

//------------------------------------------------------------------------------
void Log::FlushWorkerMessages()
{
	std::deque<PendingLogMessage> messages;
	{
		std::lock_guard<std::mutex> lock(c_pending_mutex);
		messages.swap(c_pending_messages);
	}

	for (const PendingLogMessage& message : messages) {
		std::ostream *stream = libecap::MyHost().openDebug(message.verbosity);
		if (stream) {
			*stream << message.message;
			libecap::MyHost().closeDebug(stream);
		}
	}
}

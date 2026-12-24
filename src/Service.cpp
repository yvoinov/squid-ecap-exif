#include "Service.hpp"

#include <exception>
#include <system_error>
#include <utility>

#include "autoconf.h"

#include "Config.hpp"
#include "Constants.hpp"
#include "Log.hpp"
#include "MetadataFilterFactory.hpp"
#include "Xaction.hpp"

using namespace ExifAdapter;

namespace {

std::size_t defaultWorkerCount()
{
	const unsigned int thr_count = std::thread::hardware_concurrency();
	return thr_count > 0 ? static_cast<std::size_t>(thr_count) : 1;
}

}

Service::Service() : worker_count(defaultWorkerCount()),
	stopping(false), active_work(0) {}

Service::~Service() {
	stop();
}

std::string Service::uri() const
{
	return ECAP_SERVICE_NAME;
}

std::string Service::tag() const
{
	return PACKAGE_VERSION;
}

void Service::describe(std::ostream &os) const
{
	os << PACKAGE_NAME << " v" << PACKAGE_VERSION;
}

bool Service::makesAsyncXactions() const
{
	return true;
}

void Service::configure(const libecap::Options &options)
{
	Log(libecap::flApplication | libecap::ilDebug) << "configure";

	try {
		Config *config = Config::GetConfig();
		Config candidate(*config);
		options.visitEachOption(candidate);
		if (!candidate.GetError().empty()) {
			Log(libecap::flApplication | libecap::ilNormal) << candidate.GetError();
			return;
		}
		config->Swap(candidate);
		if (config->GetWorkerCount() != 0)
			worker_count = config->GetWorkerCount();
	} catch (const std::exception& exception) {
		Log(libecap::flApplication | libecap::ilNormal)
			<< "EXIF-eCAP: configuration failed: " << exception.what();
	} catch (...) {
		Log(libecap::flApplication | libecap::ilNormal)
			<< "EXIF-eCAP: configuration failed";
	}
}

void Service::reconfigure(const libecap::Options &options)
{
	Log(libecap::flApplication | libecap::ilDebug) << "reconfigure";

	try {
		Config *config = Config::GetConfig();
		Config candidate(*config);
		options.visitEachOption(candidate);
		if (!candidate.GetError().empty()) {
			Log(libecap::flApplication | libecap::ilNormal) << candidate.GetError();
			return;
		}
		config->Swap(candidate);
		if (config->GetWorkerCount() != 0)
			worker_count = config->GetWorkerCount();
	} catch (const std::exception& exception) {
		Log(libecap::flApplication | libecap::ilNormal)
			<< "EXIF-eCAP: configuration failed: " << exception.what();
	} catch (...) {
		Log(libecap::flApplication | libecap::ilNormal)
			<< "EXIF-eCAP: configuration failed";
	}
}

void Service::start()
{
	{
		std::lock_guard<std::mutex> lock(work_mutex);
		if (!workers.empty()) return;
		stopping = false;
	}

	try {
		for (std::size_t i = 0; i < worker_count; ++i)
			workers.emplace_back(&Service::worker, this);
	} catch (const std::system_error& exception) {
		stop();
		Log(libecap::flApplication | libecap::ilNormal)
			<< "EXIF-eCAP: unable to start worker thread: " << exception.what();
		return;
	} catch (...) {
		stop();
		Log(libecap::flApplication | libecap::ilNormal)
			<< "EXIF-eCAP: unable to start worker threads";
		return;
	}

	Log(libecap::flApplication | libecap::ilDebug) << "started " << workers.size() << " worker threads";
}

void Service::suspend(timeval &timeout)
{
	bool active = false;
	{
		std::lock_guard<std::mutex> lock(work_mutex);
		active = active_work != 0 || !work_queue.empty();
	}

	if (!active) {
		std::lock_guard<std::mutex> lock(ready_mutex);
		active = !ready_queue.empty();
	}

	if (active && (timeout.tv_sec > 0 ||
		timeout.tv_usec > Constants::async_event_poll_interval_usec)) {
		timeout.tv_sec = 0;
		timeout.tv_usec = Constants::async_event_poll_interval_usec;
	}
}

void Service::resume()
{
	Log::FlushWorkerMessages();
	std::deque<libecap::shared_ptr<Xaction> > queue;
	{
		std::lock_guard<std::mutex> lock(ready_mutex);
		queue.swap(ready_queue);
	}

	for (const libecap::shared_ptr<Xaction> &x : queue)
		x->resumeHost();
}

void Service::stop()
{
	{
		std::lock_guard<std::mutex> lock(work_mutex);
		stopping = true;
	}
	work_condition.notify_all();

	for (std::thread &thread : workers)
		if (thread.joinable()) thread.join();
	workers.clear();
	Log::FlushWorkerMessages();

	{
		std::lock_guard<std::mutex> lock(work_mutex);
		work_queue.clear();
		active_work = 0;
	}
	{
		std::lock_guard<std::mutex> lock(ready_mutex);
		ready_queue.clear();
	}
}

void Service::retire()
{
	stop();
}

bool Service::wantsUrl(const char *url) const
{
	static_cast<void>(url);
	return true;
}

Service::MadeXactionPointer Service::makeXaction(libecap::host::Xaction *hostx)
{
	try {
		libecap::shared_ptr<Xaction> x(new Xaction(this, hostx));
		x->setSelf(x);
		return x;
	} catch (...) {
		Log(libecap::flApplication | libecap::ilNormal)
			<< "EXIF-eCAP: failed to create transaction";
		return MadeXactionPointer();
	}
}

bool Service::enqueue(libecap::shared_ptr<Xaction> x)
{
	{
		std::lock_guard<std::mutex> lock(work_mutex);
		if (stopping) return false;
		try {
			work_queue.push_back(std::move(x));
		} catch (...) {
			return false;
		}
	}
	work_condition.notify_one();
	return true;
}

void Service::ready(libecap::shared_ptr<Xaction> x)
{
	std::lock_guard<std::mutex> work_lock(work_mutex);
	if (stopping) return;

	std::lock_guard<std::mutex> ready_lock(ready_mutex);
	try {
		ready_queue.push_back(std::move(x));
	} catch (...) {
		Log(libecap::flApplication | libecap::ilNormal)
			<< "EXIF-eCAP: failed to queue completed transaction";
	}
}

void Service::worker()
{
	Log::SetWorkerThread(true);
	for (;;) {
		libecap::shared_ptr<Xaction> x;
		{
			std::unique_lock<std::mutex> lock(work_mutex);
			work_condition.wait(lock, [this] {
				return stopping || !work_queue.empty();
			});

			if (stopping && work_queue.empty()) {
				Log::SetWorkerThread(false);
				return;
			}

			x = std::move(work_queue.front());
			work_queue.pop_front();
			++active_work;
		}

		x->process();
		ready(std::move(x));

		{
			std::lock_guard<std::mutex> lock(work_mutex);
			--active_work;
		}
	}
}

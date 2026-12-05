
#include "Service.hpp"

#include <algorithm>
#include <iostream>
#include <system_error>

#include <libecap/common/errors.h>

#include "autoconf.h"

#include "Config.hpp"
#include "Log.hpp"
#include "MetadataFilterFactory.hpp"
#include "Xaction.hpp"

using namespace ExifAdapter;

namespace {

constexpr std::size_t c_max_worker_count = 64;
constexpr long c_async_poll_interval_usec = 10000;

std::size_t DefaultWorkerCount()
{
	const unsigned int count = std::thread::hardware_concurrency();
	return count > 0 ? std::min<std::size_t>(count, c_max_worker_count) : 1;
}

}

Service::Service()
	: worker_count(DefaultWorkerCount()), stopping(false), active_work(0) {}

Service::~Service()
{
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

	Config *config = Config::GetConfig();
	options.visitEachOption(*config);
	if (config->GetWorkerCount() != 0)
		worker_count = config->GetWorkerCount();
	(void) MetadataFilterFactory::GetFilters();
}

void Service::reconfigure(const libecap::Options &options)
{
	Log(libecap::flApplication | libecap::ilDebug) << "reconfigure";
	Config *config = Config::GetConfig();
	options.visitEachOption(*config);
	if (config->GetWorkerCount() != 0)
		worker_count = config->GetWorkerCount();
}

void Service::start()
{
	{
		std::lock_guard<std::mutex> lock(work_mutex);
		if (!workers.empty())
			return;
		stopping = false;
	}

	try {
		for (std::size_t i = 0; i < worker_count; ++i)
			workers.emplace_back(&Service::worker, this);
	}
	catch (const std::system_error &e) {
		{
			std::lock_guard<std::mutex> lock(work_mutex);
			stopping = true;
		}
		work_condition.notify_all();

		for (std::thread &thread : workers)
			if (thread.joinable())
				thread.join();
		workers.clear();

		throw libecap::TextException(std::string("EXIF-eCAP: unable to start worker thread: ") + e.what());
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

	if (active && (timeout.tv_sec > 0 || timeout.tv_usec > c_async_poll_interval_usec)) {
		timeout.tv_sec = 0;
		timeout.tv_usec = c_async_poll_interval_usec;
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
		if (thread.joinable())
			thread.join();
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
	libecap::shared_ptr<Xaction> x(new Xaction(this, hostx));
	x->setSelf(x);
	return x;
}

bool Service::enqueue(const libecap::shared_ptr<Xaction> &x)
{
	{
		std::lock_guard<std::mutex> lock(work_mutex);
		if (stopping)
			return false;
		work_queue.push_back(x);
	}
	work_condition.notify_one();
	return true;
}

void Service::ready(const libecap::shared_ptr<Xaction> &x)
{
	std::lock_guard<std::mutex> work_lock(work_mutex);
	if (stopping)
		return;

	std::lock_guard<std::mutex> ready_lock(ready_mutex);
	ready_queue.push_back(x);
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

			x = work_queue.front();
			work_queue.pop_front();
			++active_work;
		}

		x->process();
		ready(x);

		{
			std::lock_guard<std::mutex> lock(work_mutex);
			--active_work;
		}
	}
}

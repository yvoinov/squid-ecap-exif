#ifndef EXIF_ADAPTER_SERVICE_HPP
#define EXIF_ADAPTER_SERVICE_HPP

#include <cstddef>
#include <condition_variable>
#include <deque>
#include <mutex>
#include <thread>
#include <vector>

#include <libecap/adapter/service.h>
#include <libecap/common/forward.h>

namespace ExifAdapter {

class Xaction;

class Service: public libecap::adapter::Service {
public:
	Service();
	virtual ~Service();

	virtual std::string uri() const;
	virtual std::string tag() const;
	virtual void describe(std::ostream &os) const;
	virtual bool makesAsyncXactions() const;

	virtual void configure(const libecap::Options &cfg);
	virtual void reconfigure(const libecap::Options &cfg);

	virtual void start();
	virtual void suspend(timeval &timeout);
	virtual void resume();
	virtual void stop();
	virtual void retire();

	virtual bool wantsUrl(const char *url) const;
	virtual MadeXactionPointer makeXaction(libecap::host::Xaction *hostx);

	bool enqueue(libecap::shared_ptr<Xaction> x);
	void ready(libecap::shared_ptr<Xaction> x);

private:
	void worker();

	std::mutex work_mutex;
	std::condition_variable work_condition;
	std::deque<libecap::shared_ptr<Xaction> > work_queue;
	std::mutex ready_mutex;
	std::deque<libecap::shared_ptr<Xaction> > ready_queue;
	std::vector<std::thread> workers;
	std::size_t worker_count;
	bool stopping;
	std::size_t active_work;
};

}

#endif

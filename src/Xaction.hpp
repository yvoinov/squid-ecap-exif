#ifndef __XACTION_HPP__
#define __XACTION_HPP__

#include <atomic>
#include <cstdint>
#include <mutex>
#include <string>

#include <libecap/common/forward.h>
#include <libecap/adapter/xaction.h>

#include "ContentIO.hpp"
#include "MetadataFilter.hpp"

namespace ExifAdapter {

class Service;

class Xaction: public libecap::adapter::Xaction {
public:
	Xaction(Service *service, libecap::host::Xaction *x);
	virtual ~Xaction();

	void setSelf(const libecap::shared_ptr<Xaction> &self);
	void process();
	void resumeHost();

	virtual const libecap::Area option(const libecap::Name &name) const;
	virtual void visitEachOption(libecap::NamedValueVisitor &visitor) const;

	virtual void start();
	virtual void stop();
	virtual void resume();

	virtual void abDiscard();
	virtual void abMake();
	virtual void abMakeMore();
	virtual void abStopMaking();

	virtual libecap::Area abContent(libecap::size_type offset, libecap::size_type size);
	virtual void abContentShift(libecap::size_type size);

	virtual void noteVbContentDone(bool at_end);
	virtual void noteVbContentAvailable();

private:
	bool shouldProcess(const std::string& content_type) const;
	void createAdaptedContentIo(const std::string& content_type);
	std::string getContentType() const;
	void stopVb();

	Service *service;
	libecap::host::Xaction *hostx;
	libecap::weak_ptr<Xaction> self;

	enum class OpState { opUndecided, opOn, opComplete, opNever };
	OpState receivingVb;
	OpState sendingAb;

	libecap::size_type vb_offset;
	bool vb_at_end;

	libecap::shared_ptr<ContentIO> content;
	libecap::shared_ptr<MetadataFilter> filter;

	std::atomic<bool> stopped;
	std::mutex result_mutex;
	bool processing_failed;
	std::string filter_error;
	std::uint64_t content_length;
#ifdef MEASURE_EXECUTION_TIME
	std::uint64_t start_time;
	std::uint64_t first_data_received_time;
	std::uint64_t all_data_received_time;
	std::uint64_t data_processed_time;
#endif
};

}

#endif

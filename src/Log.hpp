#ifndef EXIF_ADAPTER_LOG_HPP
#define EXIF_ADAPTER_LOG_HPP

#include <iostream>
#include <sstream>

#include <libecap/common/log.h>

namespace ExifAdapter {

class Log {
public:
	Log(const libecap::LogVerbosity& verbosity);
	~Log();

	template <class T>
	const Log& operator <<(const T &msg) const
	{
		if (worker_context) {
			if (!discard)
				worker_stream << msg;
		} else if (debug_stream) {
			*debug_stream << msg;
		}

		return *this;
	}

	static void SetWorkerThread(bool enabled);
	static bool IsWorkerThread();
	static void FlushWorkerMessages();

private:
	Log(const Log&);
	Log &operator=(const Log&);

	std::ostream *debug_stream;
	libecap::LogVerbosity verbosity;
	mutable std::ostringstream worker_stream;
	bool worker_context;
	bool discard;
};

}

#endif

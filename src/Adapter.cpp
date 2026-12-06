#include <libecap/common/registry.h>

#include "Service.hpp"

// create the adapter and register with libecap to reach the host application
namespace {
	class ServiceRegistrar {
	public:
		ServiceRegistrar() {
			libecap::RegisterVersionedService(new ExifAdapter::Service);
		}
	};

	ServiceRegistrar registered;
}

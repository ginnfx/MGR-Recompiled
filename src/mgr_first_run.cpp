#include "mgr_first_run.h"

#include <CoreFoundation/CoreFoundation.h>
#include <IOKit/IOKitLib.h>

namespace mgr_first_run {

int GpuCoreCount() {
  io_iterator_t services = IO_OBJECT_NULL;
  if (IOServiceGetMatchingServices(kIOMainPortDefault, IOServiceMatching("AGXAccelerator"),
                                   &services) != KERN_SUCCESS)
    return 0;
  int cores = 0;
  for (io_object_t service; cores == 0 && (service = IOIteratorNext(services)) != IO_OBJECT_NULL;) {
    if (CFTypeRef value = IORegistryEntryCreateCFProperty(service, CFSTR("gpu-core-count"),
                                                          kCFAllocatorDefault, 0)) {
      if (CFGetTypeID(value) == CFNumberGetTypeID())
        CFNumberGetValue(CFNumberRef(value), kCFNumberIntType, &cores);
      CFRelease(value);
    }
    IOObjectRelease(service);
  }
  IOObjectRelease(services);
  return cores;
}

}  // namespace mgr_first_run

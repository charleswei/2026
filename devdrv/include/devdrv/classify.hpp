#pragma once

#include "devdrv/types.hpp"

#include <string>

namespace devdrv {

struct Classification {
  bool missing = false;
  std::string status;
  std::string detail;
};

// True when Device Manager is reporting that this device has no usable driver.
// A driver that is installed but failing (for example code 39) is not missing.
bool IsDriverMissing(const DeviceRecord& device);

Classification ClassifyDevice(const DeviceRecord& device);

}  // namespace devdrv

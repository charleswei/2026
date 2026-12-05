#pragma once

#include "devdrv/platform.hpp"

namespace devdrv {

// Opens the driver-install window. Only built on Windows.
int RunDriverWindow(const ScanOptions& options);

}  // namespace devdrv

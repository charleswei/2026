#pragma once

#include "devdrv/types.hpp"

#include <string>
#include <vector>

namespace devdrv {

std::string BuildReport(const std::vector<DeviceRecord>& devices,
                        const std::vector<UpdateCandidate>& updates,
                        bool windowsUpdateQueried,
                        bool missingOnly,
                        const std::string& note,
                        const std::string& warning);

}  // namespace devdrv

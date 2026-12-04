#pragma once

#include "devdrv/types.hpp"

#include <string>
#include <vector>

namespace devdrv {

// Fills UpdateCandidate::index with positions in the process-wide Windows
// Update cache. InstallOfficialUpdates uses those positions.
std::vector<UpdateCandidate> SearchOfficialUpdates(std::string& error);

}  // namespace devdrv

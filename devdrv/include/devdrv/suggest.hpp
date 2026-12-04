#pragma once

#include "devdrv/types.hpp"

#include <vector>

namespace devdrv {

HardwareIdentity ParseHardwareId(const std::string& hardwareId);

const Vendor* LookupPciVendor(const std::string& vendorId);
const Vendor* LookupUsbVendor(const std::string& vendorId);

// Rank official Windows Update packages for this device, then add the chip
// vendor and, when it differs, the board/PC vendor. Nothing here downloads a
// file. canInstall is set only for a Windows Update match.
std::vector<DriverSuggestion> SuggestOfficialDrivers(
    const DeviceRecord& device,
    const std::vector<UpdateCandidate>& updates,
    bool windowsUpdateQueried);

}  // namespace devdrv

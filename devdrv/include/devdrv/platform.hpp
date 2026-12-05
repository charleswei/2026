#pragma once

#include "devdrv/types.hpp"

#include <string>
#include <vector>

namespace devdrv {

struct ScanOptions {
  bool demo = false;
  bool searchOnline = true;
  bool install = false;
  bool yes = false;
  bool missingOnly = false;
  bool help = false;
  bool console = false;
};

struct ScanResult {
  std::vector<DeviceRecord> devices;
  std::vector<UpdateCandidate> updates;
  std::string note;
  std::string warning;
  bool live = false;
  bool windowsUpdateQueried = false;
};

ScanResult MakeDemoScan();

// On Windows this reads Device Manager. Elsewhere it returns the demo scan.
// fatalError is set only when the machine could not be read at all.
ScanResult ScanMachine(const ScanOptions& options, std::string& fatalError);

bool IsRunningElevated();

// Install the Windows Update packages chosen by index. message is always set.
bool InstallOfficialUpdates(const std::vector<int>& updateIndexes,
                            std::string& message);

}  // namespace devdrv

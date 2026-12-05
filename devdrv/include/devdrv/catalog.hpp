#pragma once

#include "devdrv/platform.hpp"

#include <string>
#include <vector>

namespace devdrv {

enum class PackageIcon {
  Generic,
  Chipset,
  Power,
  Audio,
  Display,
  Network,
  Amt,
  Bluetooth,
  Camera,
  Usb,
  Storage,
};

enum class PackageAction {
  Installed,
  Update,
  Install,
};

struct DriverPackage {
  std::string instanceId;
  std::string name;
  std::string typeLabel;
  std::string sizeText;
  std::string version;
  std::string url;
  std::string advice;
  PackageIcon icon = PackageIcon::Generic;
  PackageAction action = PackageAction::Installed;
  int updateIndex = -1;
  bool checked = false;
};

struct Catalog {
  std::string model;
  std::string operatingSystem;
  std::string version = "1.0.0";
  std::vector<DriverPackage> packages;
};

const char* ActionLabel(PackageAction action);

// Sample list laid out like a driver-install window: one row needs an update,
// the rest are already installed.
Catalog MakeDemoCatalog();

// Turns a device-manager scan into the rows shown in the window.
Catalog BuildCatalog(const ScanResult& result);

}  // namespace devdrv

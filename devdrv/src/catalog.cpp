#include "devdrv/catalog.hpp"

#include "devdrv/classify.hpp"
#include "devdrv/suggest.hpp"
#include "devdrv/text.hpp"

#include <algorithm>
#include <string>

namespace devdrv {
namespace {

bool Contains(const std::string& text, const char* piece) {
  return text.find(piece) != std::string::npos;
}

bool ContainsAscii(const std::string& text, const char* piece) {
  return AsciiUpper(text).find(AsciiUpper(piece)) != std::string::npos;
}

bool NoiseClass(const std::string& className) {
  const char* noise[] = {"Volume",         "SoftwareComponent", "SoftwareDevice", "PrintQueue",
                         "Computer",       "AudioEndpoint",     "NetClient",      "NetService",
                         "Monitor",        "Extension",         "PrintQueue",     "Processor"};
  for (const char* name : noise) {
    if (AsciiEqual(className, name)) {
      return true;
    }
  }
  return false;
}

bool InterestingSystem(const std::string& name) {
  const char* keys[] = {"芯片", "Chipset", "Management Engine", "AMT", "MEI", "电源", "Power",
                        "声卡", "Audio", "以太网", "Ethernet", "显卡", "Graphics", "蓝牙",
                        "Bluetooth", "无线", "Wireless", "Wi-Fi", "读卡器"};
  for (const char* key : keys) {
    if (Contains(name, key) || ContainsAscii(name, key)) {
      return true;
    }
  }
  return false;
}

bool ShouldList(const DeviceRecord& device) {
  if (IsDriverMissing(device)) {
    return true;
  }
  if (device.className.empty() || NoiseClass(device.className)) {
    return false;
  }
  if (AsciiEqual(device.className, "System")) {
    return InterestingSystem(device.name);
  }
  const char* shown[] = {"Net",     "Display", "MEDIA",        "Bluetooth", "Camera",
                         "Image",   "HDC",     "SCSIAdapter",  "Keyboard",  "Mouse",
                         "USB",     "HIDClass", "Ports",       "Firmware",  "SmartCardReader"};
  for (const char* name : shown) {
    if (AsciiEqual(device.className, name)) {
      return true;
    }
  }
  return false;
}

PackageIcon IconFor(const std::string& typeLabel) {
  if (typeLabel == "主板") return PackageIcon::Chipset;
  if (typeLabel == "电源") return PackageIcon::Power;
  if (typeLabel == "声卡") return PackageIcon::Audio;
  if (typeLabel == "显卡") return PackageIcon::Display;
  if (typeLabel == "有线网卡" || typeLabel == "无线网卡" || typeLabel == "网卡") {
    return PackageIcon::Network;
  }
  if (typeLabel == "AMT") return PackageIcon::Amt;
  if (typeLabel == "蓝牙") return PackageIcon::Bluetooth;
  if (typeLabel == "摄像头") return PackageIcon::Camera;
  if (typeLabel == "USB") return PackageIcon::Usb;
  if (typeLabel == "存储" || typeLabel == "读卡器") return PackageIcon::Storage;
  return PackageIcon::Generic;
}

std::string TypeLabel(const DeviceRecord& device) {
  const std::string& name = device.name;
  if (ContainsAscii(name, "Management Engine") || ContainsAscii(name, "AMT") ||
      Contains(name, "管理引擎")) {
    return "AMT";
  }
  if (Contains(name, "芯片组") || ContainsAscii(name, "Chipset")) {
    return "主板";
  }
  if (Contains(name, "电源") || ContainsAscii(name, "Power")) {
    return "电源";
  }
  if (Contains(name, "读卡器") || ContainsAscii(name, "Card Reader")) {
    return "读卡器";
  }
  if (AsciiEqual(device.className, "Display") || Contains(name, "显卡") ||
      ContainsAscii(name, "Graphics")) {
    return "显卡";
  }
  if (AsciiEqual(device.className, "MEDIA") || Contains(name, "声卡") ||
      ContainsAscii(name, "Audio")) {
    return "声卡";
  }
  if (AsciiEqual(device.className, "Bluetooth") || Contains(name, "蓝牙") ||
      ContainsAscii(name, "Bluetooth")) {
    return "蓝牙";
  }
  if (AsciiEqual(device.className, "Camera") || AsciiEqual(device.className, "Image") ||
      Contains(name, "摄像")) {
    return "摄像头";
  }
  if (AsciiEqual(device.className, "Net") || Contains(name, "网卡") ||
      ContainsAscii(name, "Ethernet") || ContainsAscii(name, "Wireless") ||
      ContainsAscii(name, "Wi-Fi")) {
    if (Contains(name, "无线") || ContainsAscii(name, "Wireless") || ContainsAscii(name, "Wi-Fi") ||
        ContainsAscii(name, "WiFi")) {
      return "无线网卡";
    }
    if (Contains(name, "以太网") || ContainsAscii(name, "Ethernet") || ContainsAscii(name, "GbE") ||
        ContainsAscii(name, "LAN") || ContainsAscii(name, "PRO/1000")) {
      return "有线网卡";
    }
    return "网卡";
  }
  if (AsciiEqual(device.className, "USB")) return "USB";
  if (AsciiEqual(device.className, "Keyboard")) return "键盘";
  if (AsciiEqual(device.className, "Mouse") || AsciiEqual(device.className, "HIDClass")) {
    return "鼠标";
  }
  if (AsciiEqual(device.className, "HDC") || AsciiEqual(device.className, "SCSIAdapter")) {
    return "存储";
  }
  return "设备";
}

DriverPackage PackageFromDevice(const DeviceRecord& device, const ScanResult& result) {
  DriverPackage package;
  package.instanceId = device.instanceId;
  package.name = device.name.empty() ? "未知设备" : device.name;
  package.typeLabel = TypeLabel(device);
  package.icon = IconFor(package.typeLabel);
  package.sizeText = "—";
  package.version = device.driverVersion.empty() ? "—" : device.driverVersion;

  const std::vector<DriverSuggestion> suggestions =
      SuggestOfficialDrivers(device, result.updates, result.windowsUpdateQueried);
  const DriverSuggestion* windowsUpdate = nullptr;
  const DriverSuggestion* withUrl = nullptr;
  for (const DriverSuggestion& suggestion : suggestions) {
    if (windowsUpdate == nullptr && suggestion.canInstall) {
      windowsUpdate = &suggestion;
    }
    if (withUrl == nullptr && !suggestion.url.empty()) {
      withUrl = &suggestion;
    }
  }
  if (!suggestions.empty()) {
    package.advice = suggestions.front().advice;
  }
  if (withUrl != nullptr) {
    package.url = withUrl->url;
  } else if (windowsUpdate != nullptr) {
    package.url = windowsUpdate->url;
  }

  const bool missing = IsDriverMissing(device);
  if (!missing && windowsUpdate != nullptr) {
    package.action = PackageAction::Update;
    package.updateIndex = windowsUpdate->updateIndex;
  } else if (missing) {
    package.action = PackageAction::Install;
    if (windowsUpdate != nullptr) {
      package.updateIndex = windowsUpdate->updateIndex;
    }
  } else {
    package.action = PackageAction::Installed;
  }
  return package;
}

DriverPackage DemoRow(const char* name, const char* type, const char* size, const char* version,
                      PackageAction action, const char* url) {
  DriverPackage package;
  package.name = name;
  package.typeLabel = type;
  package.sizeText = size;
  package.version = version;
  package.action = action;
  package.icon = IconFor(type);
  package.url = url == nullptr ? "" : url;
  package.instanceId = std::string("demo\\") + type + "\\" + version;
  return package;
}

}  // namespace

const char* ActionLabel(PackageAction action) {
  switch (action) {
    case PackageAction::Update:
      return "更新";
    case PackageAction::Install:
      return "安装";
    case PackageAction::Installed:
      return "已安装";
  }
  return "已安装";
}

Catalog MakeDemoCatalog() {
  Catalog catalog;
  catalog.model = "ThinkPad T470s";
  catalog.operatingSystem = "Windows 10 64-bit_2009";
  catalog.version = "1.0.0";
  const char* intel = "https://www.intel.com/content/www/us/en/download-center/home.html";
  const char* realtek = "https://www.realtek.com/Download/Overview";
  catalog.packages = {
      DemoRow("Intel Management Engine 11.8 程序(Windows 11 21H2 及之后版本/Windows 10 64-bit)",
              "AMT", "219.4MB", "2313.4.16.0", PackageAction::Update, intel),
      DemoRow("Intel主板芯片组驱动程序(Windows 10 64-bit)", "主板", "1.1MB", "10.1.5.2",
              PackageAction::Installed, intel),
      DemoRow("Lenovo 电源管理驱动(Windows 11 21H2 及之后版本/Windows 10 64-bit 1607 及之后版本)",
              "电源", "1.4MB", "1.69.168.0", PackageAction::Installed, nullptr),
      DemoRow("Realtek声卡驱动程序(Windows 10 64-bit/Windows 11)", "声卡", "94.2MB", "6.0.9239.1",
              PackageAction::Installed, realtek),
      DemoRow("Intel HD显卡驱动程序(Windows 10 64-bit 1709 及之后版本)", "显卡", "281.5MB",
              "30.0.100.9865", PackageAction::Installed, intel),
      DemoRow("Intel PRO/1000 以太网驱动程序(Windows 10 64-bit 1809 及之后版本)", "有线网卡",
              "1.5MB", "12.18.9.8", PackageAction::Installed, intel),
      DemoRow("Intel Wireless-AC 8265 无线网卡驱动程序", "无线网卡", "45.2MB", "20.70.0.5",
              PackageAction::Installed, intel),
      DemoRow("Intel 蓝牙驱动程序", "蓝牙", "8.6MB", "20.100.6.2", PackageAction::Installed,
              intel),
      DemoRow("Realtek 读卡器驱动程序", "读卡器", "0.8MB", "10.0.17763.1", PackageAction::Installed,
              realtek),
  };
  return catalog;
}

Catalog BuildCatalog(const ScanResult& result) {
  Catalog catalog;
  catalog.version = "1.0.0";
  for (const DeviceRecord& device : result.devices) {
    if (!ShouldList(device)) {
      continue;
    }
    catalog.packages.push_back(PackageFromDevice(device, result));
  }
  std::stable_sort(catalog.packages.begin(), catalog.packages.end(),
                   [](const DriverPackage& left, const DriverPackage& right) {
                     const int leftRank = left.action == PackageAction::Installed ? 1 : 0;
                     const int rightRank = right.action == PackageAction::Installed ? 1 : 0;
                     if (leftRank != rightRank) {
                       return leftRank < rightRank;
                     }
                     return left.name < right.name;
                   });
  return catalog;
}

}  // namespace devdrv

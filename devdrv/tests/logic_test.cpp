#include "devdrv/catalog.hpp"
#include "devdrv/classify.hpp"
#include "devdrv/platform.hpp"
#include "devdrv/report.hpp"
#include "devdrv/suggest.hpp"

#include <iostream>
#include <string>

namespace {

int g_failed = 0;
int g_checks = 0;

void Check(bool condition, const char* text, int line) {
  ++g_checks;
  if (!condition) {
    std::cerr << "FAIL " << line << ": " << text << "\n";
    ++g_failed;
  }
}

#define CHECK(condition) Check((condition), #condition, __LINE__)

devdrv::DeviceRecord MissingNic() {
  devdrv::DeviceRecord device;
  device.name = "以太网控制器";
  device.className = "Net";
  device.problemCode = devdrv::kProblemFailedInstall;
  device.installState = devdrv::kInstallStateFailed;
  device.hardwareIds = {"PCI\\VEN_10EC&DEV_8168&SUBSYS_86721043&REV_15",
                        "PCI\\VEN_10EC&DEV_8168&SUBSYS_86721043"};
  device.compatibleIds = {"PCI\\VEN_10EC&DEV_8168"};
  return device;
}

}  // namespace

int main() {
  using namespace devdrv;

  DeviceRecord working;
  working.name = "键盘";
  working.className = "Keyboard";
  working.hasDriver = true;
  CHECK(!IsDriverMissing(working));
  CHECK(ClassifyDevice(working).status == "已安装");
  CHECK(ClassifyDevice(working).detail.find("工作正常") != std::string::npos);

  DeviceRecord code28;
  code28.problemCode = kProblemFailedInstall;
  code28.hasDriver = true;
  CHECK(IsDriverMissing(code28));
  CHECK(ClassifyDevice(code28).status == "未安装驱动程序");
  CHECK(ClassifyDevice(code28).detail.find("28") != std::string::npos);

  DeviceRecord code18;
  code18.problemCode = kProblemReinstall;
  code18.hasDriver = true;
  CHECK(IsDriverMissing(code18));
  CHECK(ClassifyDevice(code18).detail.find("18") != std::string::npos);

  DeviceRecord failedState;
  failedState.installState = kInstallStateFailed;
  failedState.hasDriver = true;
  CHECK(IsDriverMissing(failedState));
  CHECK(ClassifyDevice(failedState).detail.find("安装状态为失败") != std::string::npos);

  DeviceRecord notConfigured;
  notConfigured.problemCode = kProblemNotConfigured;
  notConfigured.hasDriver = false;
  notConfigured.className = "Net";
  CHECK(IsDriverMissing(notConfigured));

  DeviceRecord configuredWithDriver = notConfigured;
  configuredWithDriver.hasDriver = true;
  CHECK(!IsDriverMissing(configuredWithDriver));

  DeviceRecord disabled;
  disabled.problemCode = kProblemDisabled;
  disabled.hasProblem = true;
  disabled.hasDriver = true;
  disabled.className = "Bluetooth";
  CHECK(!IsDriverMissing(disabled));
  CHECK(ClassifyDevice(disabled).status == "已安装");
  CHECK(ClassifyDevice(disabled).detail.find("禁用") != std::string::npos);

  DeviceRecord loadFailed;
  loadFailed.problemCode = kProblemDriverFailedLoad;
  loadFailed.hasDriver = true;
  loadFailed.className = "Net";
  CHECK(!IsDriverMissing(loadFailed));
  CHECK(ClassifyDevice(loadFailed).detail.find("加载失败") != std::string::npos);

  DeviceRecord unknown;
  unknown.className = "Unknown";
  unknown.problemCode = 31;
  unknown.hasDriver = false;
  CHECK(IsDriverMissing(unknown));

  DeviceRecord runningWithoutKey;
  runningWithoutKey.problemCode = 0;
  runningWithoutKey.hasDriver = false;
  CHECK(!IsDriverMissing(runningWithoutKey));

  const HardwareIdentity pci =
      ParseHardwareId("PCI\\VEN_10ec&DEV_8168&SUBSYS_86721043&REV_15");
  CHECK(pci.bus == "PCI");
  CHECK(pci.vendorId == "10EC");
  CHECK(pci.deviceId == "8168");
  CHECK(pci.subsystemVendorId == "1043");
  CHECK(!pci.usbStyle);

  const HardwareIdentity usb = ParseHardwareId("USB\\VID_0bda&PID_8153");
  CHECK(usb.vendorId == "0BDA");
  CHECK(usb.deviceId == "8153");
  CHECK(usb.usbStyle);

  const HardwareIdentity audio = ParseHardwareId("HDAUDIO\\FUNC_01&VEN_10EC&DEV_0892");
  CHECK(audio.bus == "HDAUDIO");
  CHECK(audio.vendorId == "10EC");
  CHECK(audio.deviceId == "0892");
  CHECK(!audio.usbStyle);

  CHECK(LookupPciVendor("10ec") != nullptr);
  CHECK(std::string(LookupPciVendor("10EC")->name) == "Realtek");
  CHECK(std::string(LookupUsbVendor("0bda")->name) == "Realtek");
  CHECK(std::string(LookupPciVendor("1043")->name) == "ASUS");
  CHECK(LookupPciVendor("ZZZZ") == nullptr);

  UpdateCandidate intel;
  intel.index = 0;
  intel.title = "Intel - Net - 12.19.1.32";
  intel.hardwareId = "PCI\\VEN_8086&DEV_15B8";

  UpdateCandidate generic;
  generic.index = 1;
  generic.title = "generic-realtek";
  generic.publisher = "Realtek";
  generic.hardwareId = "pci\\ven_10ec&dev_8168";
  generic.date = "2024-11-27";
  generic.supportUrl = "https://www.realtek.com/Download/Overview";

  UpdateCandidate specific;
  specific.index = 2;
  specific.title = "specific-realtek";
  specific.hardwareId = "PCI\\VEN_10EC&DEV_8168&SUBSYS_86721043";
  specific.date = "2024-12-01";

  const std::vector<DriverSuggestion> suggestions =
      SuggestOfficialDrivers(MissingNic(), {intel, generic, specific}, true);
  CHECK(suggestions.size() >= 2);
  CHECK(suggestions[0].kind == SuggestionKind::WindowsUpdate);
  CHECK(suggestions[0].title == "specific-realtek");
  CHECK(suggestions[0].canInstall);
  CHECK(suggestions[1].title == "generic-realtek");
  CHECK(suggestions[0].score > suggestions[1].score);
  bool sawIntel = false;
  bool sawRealtekSite = false;
  bool sawAsus = false;
  for (const DriverSuggestion& suggestion : suggestions) {
    if (suggestion.title == intel.title) {
      sawIntel = true;
    }
    if (suggestion.kind == SuggestionKind::ChipVendor &&
        suggestion.url.find("realtek.com") != std::string::npos) {
      sawRealtekSite = true;
    }
    if (suggestion.kind == SuggestionKind::BoardVendor &&
        suggestion.url.find("asus.com") != std::string::npos) {
      sawAsus = true;
    }
    if (suggestion.kind != SuggestionKind::WindowsUpdate) {
      CHECK(!suggestion.canInstall);
    }
  }
  CHECK(!sawIntel);
  CHECK(sawRealtekSite);
  CHECK(sawAsus);

  DeviceRecord prefixOnly;
  prefixOnly.problemCode = kProblemFailedInstall;
  prefixOnly.hardwareIds = {"PCI\\VEN_10EC&DEV_8168&SUBSYS_111110EC&REV_15"};
  UpdateCandidate prefixed;
  prefixed.index = 0;
  prefixed.title = "prefix-match";
  prefixed.hardwareId = "PCI\\VEN_10EC&DEV_8168";
  const std::vector<DriverSuggestion> prefixSuggestions =
      SuggestOfficialDrivers(prefixOnly, {prefixed}, true);
  CHECK(!prefixSuggestions.empty());
  CHECK(prefixSuggestions[0].canInstall);
  CHECK(prefixSuggestions[0].title == "prefix-match");

  UpdateCandidate vendorOnly;
  vendorOnly.index = 3;
  vendorOnly.title = "vendor-only";
  vendorOnly.hardwareId = "PCI\\VEN_10EC";
  const std::vector<DriverSuggestion> vendorSuggestions =
      SuggestOfficialDrivers(prefixOnly, {vendorOnly}, true);
  for (const DriverSuggestion& suggestion : vendorSuggestions) {
    CHECK(suggestion.title != "vendor-only");
    CHECK(!suggestion.canInstall);
  }

  DeviceRecord sameVendor;
  sameVendor.problemCode = kProblemFailedInstall;
  sameVendor.hardwareIds = {"PCI\\VEN_10EC&DEV_8168&SUBSYS_000010EC"};
  const std::vector<DriverSuggestion> sameSuggestions =
      SuggestOfficialDrivers(sameVendor, {}, true);
  int realtekSites = 0;
  for (const DriverSuggestion& suggestion : sameSuggestions) {
    if (suggestion.url.find("realtek.com") != std::string::npos) {
      ++realtekSites;
    }
    CHECK(suggestion.url.find("asus.com") == std::string::npos);
  }
  CHECK(realtekSites == 1);

  DeviceRecord mystery;
  mystery.name = "未知 USB 设备";
  mystery.className = "Unknown";
  mystery.problemCode = kProblemFailedInstall;
  mystery.hardwareIds = {"USB\\VID_ABCD&PID_0001"};
  const std::vector<DriverSuggestion> mysterySuggestions =
      SuggestOfficialDrivers(mystery, {intel}, true);
  CHECK(mysterySuggestions.size() == 1);
  CHECK(mysterySuggestions[0].kind == SuggestionKind::ManualLookup);
  CHECK(!mysterySuggestions[0].canInstall);
  CHECK(mysterySuggestions[0].advice.find("不要安装来路不明") != std::string::npos);

  const std::vector<DriverSuggestion> notQueried =
      SuggestOfficialDrivers(mystery, {}, false);
  CHECK(notQueried[0].advice.find("联网") != std::string::npos);

  const ScanResult demo = MakeDemoScan();
  const std::string report = BuildReport(demo.devices, demo.updates, demo.windowsUpdateQueried,
                                         false, demo.note, demo.warning);
  CHECK(report.find("[已安装]") != std::string::npos);
  CHECK(report.find("[未安装]") != std::string::npos);
  CHECK(report.find("建议安装") != std::string::npos);
  CHECK(report.find("Windows 更新") != std::string::npos);
  CHECK(report.find("Realtek PCIe GBE Family Controller") != std::string::npos);
  CHECK(report.find("https://www.asus.com/support/download-center/") != std::string::npos);
  CHECK(report.find("https://www.realtek.com/Download/Overview") != std::string::npos);
  CHECK(report.find("Intel - Net - 12.19.1.32") == std::string::npos);
  CHECK(report.find("标准 PS/2 键盘") != std::string::npos);
  CHECK(report.find("不会从网上下载未知安装包") != std::string::npos);
  CHECK(report.find("共 5 个设备：已安装 3，未安装驱动程序 2。") != std::string::npos);

  const std::string brief = BuildReport(demo.devices, demo.updates, true, true, "", "");
  CHECK(brief.find("标准 PS/2 键盘") == std::string::npos);
  CHECK(brief.find("另有 3 个设备已安装驱动程序") != std::string::npos);
  CHECK(brief.find("以太网控制器") != std::string::npos);

  std::vector<DeviceRecord> onlyInstalled = {working};
  const std::string quiet = BuildReport(onlyInstalled, {intel}, true, false, "", "");
  CHECK(quiet.find("建议安装") == std::string::npos);
  CHECK(quiet.find("[未安装]") == std::string::npos);
  CHECK(quiet.find("[已安装]") != std::string::npos);
  CHECK(quiet.find(intel.title) == std::string::npos);

  const Catalog demoCatalog = MakeDemoCatalog();
  CHECK(demoCatalog.model == "ThinkPad T470s");
  CHECK(demoCatalog.operatingSystem == "Windows 10 64-bit_2009");
  CHECK(demoCatalog.packages.size() >= 6);
  CHECK(demoCatalog.packages[0].action == PackageAction::Update);
  CHECK(std::string(ActionLabel(demoCatalog.packages[0].action)) == "更新");
  CHECK(demoCatalog.packages[0].sizeText == "219.4MB");
  CHECK(demoCatalog.packages[1].action == PackageAction::Installed);
  CHECK(std::string(ActionLabel(demoCatalog.packages[1].action)) == "已安装");
  CHECK(demoCatalog.packages[5].typeLabel == "有线网卡");

  ScanResult catalogScan;
  DeviceRecord volume;
  volume.name = "系统保留";
  volume.className = "Volume";
  volume.hasDriver = true;
  DeviceRecord ethernet;
  ethernet.name = "Intel PRO/1000 以太网";
  ethernet.className = "Net";
  ethernet.instanceId = "PCI\\ETH";
  ethernet.problemCode = kProblemFailedInstall;
  ethernet.hardwareIds = {"PCI\\VEN_8086&DEV_15B8"};
  DeviceRecord graphics;
  graphics.name = "Intel HD Graphics";
  graphics.className = "Display";
  graphics.instanceId = "PCI\\GPU";
  graphics.hasDriver = true;
  graphics.driverVersion = "27.20.100.1";
  graphics.hardwareIds = {"PCI\\VEN_8086&DEV_5916"};
  catalogScan.devices = {volume, ethernet, graphics};
  catalogScan.windowsUpdateQueried = true;
  UpdateCandidate graphicsUpdate;
  graphicsUpdate.index = 7;
  graphicsUpdate.title = "Intel HD Graphics 更新";
  graphicsUpdate.hardwareId = "PCI\\VEN_8086&DEV_5916";
  graphicsUpdate.supportUrl = "https://www.intel.com/content/www/us/en/download-center/home.html";
  catalogScan.updates = {graphicsUpdate};
  const Catalog built = BuildCatalog(catalogScan);
  bool sawVolume = false;
  bool sawEthernet = false;
  bool sawGraphics = false;
  for (const DriverPackage& package : built.packages) {
    if (package.name == volume.name) sawVolume = true;
    if (package.instanceId == ethernet.instanceId) {
      sawEthernet = true;
      CHECK(package.action == PackageAction::Install);
      CHECK(package.typeLabel == "有线网卡");
    }
    if (package.instanceId == graphics.instanceId) {
      sawGraphics = true;
      CHECK(package.action == PackageAction::Update);
      CHECK(package.updateIndex == 7);
      CHECK(package.version == "27.20.100.1");
    }
  }
  CHECK(!sawVolume);
  CHECK(sawEthernet);
  CHECK(sawGraphics);

  if (g_failed != 0) {
    std::cerr << g_failed << " 项失败，共 " << g_checks << " 项检查\n";
    return 1;
  }
  std::cout << "通过 " << g_checks << " 项检查\n";
  return 0;
}

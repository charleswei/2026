#pragma once

#include <cstdint>
#include <string>
#include <vector>

namespace devdrv {

// CM_INSTALL_STATE_* from cfgmgr32.h. -1 means the enumerator could not read it.
constexpr int kInstallStateInstalled = 0;
constexpr int kInstallStateNeedsReinstall = 1;
constexpr int kInstallStateFailed = 2;
constexpr int kInstallStateFinish = 3;
constexpr int kInstallStateUnknown = -1;

// Device Manager problem codes that decide whether a driver is missing.
constexpr std::uint32_t kProblemNotConfigured = 1;
constexpr std::uint32_t kProblemReinstall = 18;
constexpr std::uint32_t kProblemDisabled = 22;
constexpr std::uint32_t kProblemFailedInstall = 28;
constexpr std::uint32_t kProblemDriverFailedLoad = 39;

struct DeviceRecord {
  std::string name;
  std::string className;
  std::string manufacturer;
  std::string instanceId;
  std::vector<std::string> hardwareIds;
  std::vector<std::string> compatibleIds;
  std::string driverProvider;
  std::string driverVersion;
  std::string driverDate;
  std::string driverInf;
  std::string driverService;
  std::uint32_t problemCode = 0;
  bool hasProblem = false;
  int installState = kInstallStateUnknown;
  bool hasDriver = false;
};

// One driver package returned by Windows Update. index refers to the
// in-process cache used by --install; it is not a hardware identifier.
struct UpdateCandidate {
  int index = -1;
  std::string title;
  std::string publisher;
  std::string manufacturer;
  std::string model;
  std::string hardwareId;
  std::string driverClass;
  std::string date;
  std::string supportUrl;
};

enum class SuggestionKind {
  WindowsUpdate,
  ChipVendor,
  BoardVendor,
  ManualLookup,
};

struct DriverSuggestion {
  SuggestionKind kind = SuggestionKind::ManualLookup;
  std::string source;
  std::string title;
  std::string publisher;
  std::string versionOrDate;
  std::string hardwareId;
  std::string url;
  std::string advice;
  bool canInstall = false;
  int updateIndex = -1;
  int score = 0;
};

struct HardwareIdentity {
  std::string bus;
  std::string vendorId;
  std::string deviceId;
  std::string subsystemVendorId;
  bool usbStyle = false;
};

struct Vendor {
  const char* id;
  const char* name;
  const char* url;
  const char* note;
};

}  // namespace devdrv

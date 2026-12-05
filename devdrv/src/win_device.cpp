#include "devdrv/platform.hpp"

#include "devdrv/classify.hpp"
#include "devdrv/console.hpp"
#include "devdrv/text.hpp"
#include "win_internal.hpp"
#include "win_text.hpp"

#include <cfgmgr32.h>
#include <setupapi.h>

#include <cstring>
#include <string>
#include <vector>

namespace devdrv {
namespace {

struct DevInfoSet {
  HDEVINFO handle = INVALID_HANDLE_VALUE;
  explicit DevInfoSet(HDEVINFO value) : handle(value) {}
  ~DevInfoSet() {
    if (handle != INVALID_HANDLE_VALUE) {
      SetupDiDestroyDeviceInfoList(handle);
    }
  }
  DevInfoSet(const DevInfoSet&) = delete;
  DevInfoSet& operator=(const DevInfoSet&) = delete;
};

struct RegKey {
  HKEY key = nullptr;
  RegKey() = default;
  ~RegKey() {
    if (key != nullptr) {
      RegCloseKey(key);
    }
  }
  RegKey(const RegKey&) = delete;
  RegKey& operator=(const RegKey&) = delete;
};

std::string CleanDeviceText(std::string text) {
  text = Trim(text);
  if (!text.empty() && text[0] == '@') {
    const std::size_t semi = text.rfind(';');
    if (semi != std::string::npos && semi + 1 < text.size()) {
      text = Trim(text.substr(semi + 1));
    }
  }
  return text;
}

bool ReadProperty(HDEVINFO set,
                  SP_DEVINFO_DATA& info,
                  DWORD property,
                  DWORD& type,
                  std::vector<BYTE>& buffer) {
  DWORD needed = 0;
  type = 0;
  if (SetupDiGetDeviceRegistryPropertyW(set, &info, property, &type, nullptr, 0, &needed)) {
    buffer.clear();
    return true;
  }
  if (GetLastError() != ERROR_INSUFFICIENT_BUFFER || needed == 0) {
    return false;
  }
  buffer.assign(needed, 0);
  if (!SetupDiGetDeviceRegistryPropertyW(set, &info, property, &type, buffer.data(), needed,
                                        nullptr)) {
    buffer.clear();
    return false;
  }
  return true;
}

std::wstring BufferToWide(const std::vector<BYTE>& buffer) {
  if (buffer.size() < sizeof(wchar_t)) {
    return {};
  }
  const auto* text = reinterpret_cast<const wchar_t*>(buffer.data());
  std::size_t count = buffer.size() / sizeof(wchar_t);
  std::size_t length = 0;
  while (length < count && text[length] != L'\0') {
    ++length;
  }
  return std::wstring(text, length);
}

std::vector<std::string> BufferToList(const std::vector<BYTE>& buffer) {
  std::vector<std::string> values;
  if (buffer.size() < sizeof(wchar_t)) {
    return values;
  }
  const auto* text = reinterpret_cast<const wchar_t*>(buffer.data());
  const std::size_t count = buffer.size() / sizeof(wchar_t);
  std::size_t index = 0;
  while (index < count && text[index] != L'\0') {
    const std::size_t start = index;
    while (index < count && text[index] != L'\0') {
      ++index;
    }
    values.push_back(WideToUtf8(std::wstring(text + start, index - start)));
    ++index;
  }
  return values;
}

std::string ReadStringProperty(HDEVINFO set, SP_DEVINFO_DATA& info, DWORD property) {
  DWORD type = 0;
  std::vector<BYTE> buffer;
  if (!ReadProperty(set, info, property, type, buffer)) {
    return {};
  }
  if (type != REG_SZ && type != REG_EXPAND_SZ) {
    return {};
  }
  return CleanDeviceText(WideToUtf8(BufferToWide(buffer)));
}

std::vector<std::string> ReadListProperty(HDEVINFO set, SP_DEVINFO_DATA& info, DWORD property) {
  DWORD type = 0;
  std::vector<BYTE> buffer;
  if (!ReadProperty(set, info, property, type, buffer)) {
    return {};
  }
  if (type == REG_MULTI_SZ) {
    return BufferToList(buffer);
  }
  if (type == REG_SZ || type == REG_EXPAND_SZ) {
    const std::string single = CleanDeviceText(WideToUtf8(BufferToWide(buffer)));
    if (single.empty()) {
      return {};
    }
    return {single};
  }
  return {};
}

bool ReadDwordProperty(HDEVINFO set, SP_DEVINFO_DATA& info, DWORD property, DWORD& value) {
  DWORD type = 0;
  std::vector<BYTE> buffer;
  if (!ReadProperty(set, info, property, type, buffer)) {
    return false;
  }
  if (type != REG_DWORD || buffer.size() < sizeof(DWORD)) {
    return false;
  }
  DWORD copy = 0;
  std::memcpy(&copy, buffer.data(), sizeof(copy));
  value = copy;
  return true;
}

std::wstring ReadRegString(HKEY key, const wchar_t* name) {
  DWORD type = 0;
  DWORD size = 0;
  LONG result = RegQueryValueExW(key, name, nullptr, &type, nullptr, &size);
  if (result != ERROR_SUCCESS || (type != REG_SZ && type != REG_EXPAND_SZ) ||
      size < sizeof(wchar_t)) {
    return {};
  }
  std::wstring value(size / sizeof(wchar_t), L'\0');
  result = RegQueryValueExW(key, name, nullptr, &type,
                            reinterpret_cast<LPBYTE>(value.data()), &size);
  if (result != ERROR_SUCCESS) {
    return {};
  }
  while (!value.empty() && value.back() == L'\0') {
    value.pop_back();
  }
  return value;
}

void ReadInstalledDriver(DeviceRecord& device, const std::wstring& driverKey) {
  if (driverKey.empty()) {
    return;
  }
  device.hasDriver = true;
  const std::wstring path = L"SYSTEM\\CurrentControlSet\\Control\\Class\\" + driverKey;
  RegKey key;
  if (RegOpenKeyExW(HKEY_LOCAL_MACHINE, path.c_str(), 0, KEY_READ, &key.key) != ERROR_SUCCESS) {
    return;
  }
  device.driverProvider = WideToUtf8(ReadRegString(key.key, L"ProviderName"));
  device.driverVersion = WideToUtf8(ReadRegString(key.key, L"DriverVersion"));
  device.driverDate = WideToUtf8(ReadRegString(key.key, L"DriverDate"));
  device.driverInf = WideToUtf8(ReadRegString(key.key, L"InfPath"));
}

DeviceRecord ReadDevice(HDEVINFO set, SP_DEVINFO_DATA& info) {
  DeviceRecord device;
  device.name = ReadStringProperty(set, info, SPDRP_FRIENDLYNAME);
  if (device.name.empty()) {
    device.name = ReadStringProperty(set, info, SPDRP_DEVICEDESC);
  }
  if (device.name.empty()) {
    device.name = "未知设备";
  }
  device.className = ReadStringProperty(set, info, SPDRP_CLASS);
  if (device.className.empty()) {
    const std::string guid = AsciiUpper(ReadStringProperty(set, info, SPDRP_CLASSGUID));
    if (guid.find("4D36E97E-E325-11CE-BFC1-08002BE10318") != std::string::npos) {
      device.className = "Unknown";
    }
  }
  device.manufacturer = ReadStringProperty(set, info, SPDRP_MFG);
  device.hardwareIds = ReadListProperty(set, info, SPDRP_HARDWAREID);
  device.compatibleIds = ReadListProperty(set, info, SPDRP_COMPATIBLEIDS);
  device.driverService = ReadStringProperty(set, info, SPDRP_SERVICE);

  wchar_t instanceId[MAX_DEVICE_ID_LEN] = {};
  if (CM_Get_Device_IDW(info.DevInst, instanceId, MAX_DEVICE_ID_LEN, 0) == CR_SUCCESS) {
    device.instanceId = WideToUtf8(instanceId);
  }

  ULONG status = 0;
  ULONG problem = 0;
  if (CM_Get_DevNode_Status(&status, &problem, info.DevInst, 0) == CR_SUCCESS) {
    device.hasProblem = (status & DN_HAS_PROBLEM) != 0;
    device.problemCode = device.hasProblem ? problem : 0;
  }

  DWORD installState = 0;
  if (ReadDwordProperty(set, info, SPDRP_INSTALL_STATE, installState)) {
    device.installState = static_cast<int>(installState);
  }

  DWORD type = 0;
  std::vector<BYTE> driverKeyBytes;
  std::wstring driverKey;
  if (ReadProperty(set, info, SPDRP_DRIVER, type, driverKeyBytes) &&
      (type == REG_SZ || type == REG_EXPAND_SZ)) {
    driverKey = BufferToWide(driverKeyBytes);
  }
  ReadInstalledDriver(device, driverKey);
  return device;
}

std::vector<DeviceRecord> EnumeratePresentDevices(std::string& error) {
  error.clear();
  HDEVINFO raw = SetupDiGetClassDevsW(nullptr, nullptr, nullptr,
                                      DIGCF_ALLCLASSES | DIGCF_PRESENT);
  if (raw == INVALID_HANDLE_VALUE) {
    error = "无法读取设备管理器（错误 " + std::to_string(GetLastError()) + "）。";
    return {};
  }
  DevInfoSet set(raw);
  std::vector<DeviceRecord> devices;
  SP_DEVINFO_DATA info{};
  for (DWORD index = 0;; ++index) {
    info = {};
    info.cbSize = sizeof(info);
    if (!SetupDiEnumDeviceInfo(set.handle, index, &info)) {
      const DWORD last = GetLastError();
      if (last == ERROR_NO_MORE_ITEMS) {
        break;
      }
      error = "枚举设备时中断（错误 " + std::to_string(last) + "）。";
      return {};
    }
    devices.push_back(ReadDevice(set.handle, info));
  }
  return devices;
}

}  // namespace

ScanResult ScanMachine(const ScanOptions& options, std::string& fatalError) {
  fatalError.clear();
  if (options.demo) {
    ScanResult demo = MakeDemoScan();
    demo.note = "演示模式：下面不是这台电脑的真实设备。";
    return demo;
  }

  WriteErr("正在读取设备管理器...\n");
  ScanResult result;
  result.live = true;
  std::string enumError;
  result.devices = EnumeratePresentDevices(enumError);
  if (!enumError.empty()) {
    fatalError = enumError;
    return {};
  }
  WriteErr("已读取 " + std::to_string(result.devices.size()) + " 个设备。\n");

  bool missing = false;
  for (const DeviceRecord& device : result.devices) {
    if (IsDriverMissing(device)) {
      missing = true;
      break;
    }
  }
  if (!missing) {
    return result;
  }
  if (!options.searchOnline) {
    result.warning = "已跳过 Windows 更新查询。";
    return result;
  }

  WriteErr("发现未安装驱动的设备，正在通过 Windows 更新搜索官方驱动，可能需要几分钟...\n");
  std::string updateError;
  result.updates = SearchOfficialUpdates(updateError);
  if (!updateError.empty()) {
    result.windowsUpdateQueried = false;
    result.warning = "Windows 更新没有查完：" + updateError +
                     "。下面仍会根据硬件 ID 给出厂商官网。";
    result.updates.clear();
    return result;
  }
  result.windowsUpdateQueried = true;
  return result;
}

bool IsRunningElevated() {
  HANDLE token = nullptr;
  if (!OpenProcessToken(GetCurrentProcess(), TOKEN_QUERY, &token)) {
    return false;
  }
  TOKEN_ELEVATION elevation{};
  DWORD size = 0;
  const BOOL ok = GetTokenInformation(token, TokenElevation, &elevation, sizeof(elevation), &size);
  CloseHandle(token);
  return ok && elevation.TokenIsElevated;
}

}  // namespace devdrv

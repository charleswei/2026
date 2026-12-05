#include "devdrv/platform.hpp"

namespace devdrv {

ScanResult MakeDemoScan() {
  ScanResult result;
  result.live = false;
  result.windowsUpdateQueried = true;
  result.note = "演示模式：下面不是这台电脑的真实设备。";

  DeviceRecord keyboard;
  keyboard.name = "标准 PS/2 键盘";
  keyboard.className = "Keyboard";
  keyboard.manufacturer = "Microsoft";
  keyboard.instanceId = "ACPI\\PNP0303\\0";
  keyboard.hardwareIds = {"ACPI\\PNP0303", "PNP0303"};
  keyboard.driverProvider = "Microsoft";
  keyboard.driverVersion = "10.0.22621.1";
  keyboard.driverDate = "2006-06-21";
  keyboard.hasDriver = true;

  DeviceRecord gpu;
  gpu.name = "NVIDIA GeForce GTX 1650";
  gpu.className = "Display";
  gpu.manufacturer = "NVIDIA";
  gpu.instanceId = "PCI\\VEN_10DE&DEV_1F99&SUBSYS_86721043&REV_A1\\4&demo";
  gpu.hardwareIds = {"PCI\\VEN_10DE&DEV_1F99&SUBSYS_86721043&REV_A1"};
  gpu.driverProvider = "NVIDIA";
  gpu.driverVersion = "32.0.15.6094";
  gpu.driverDate = "2024-09-12";
  gpu.driverInf = "oem3.inf";
  gpu.hasDriver = true;

  DeviceRecord bluetooth;
  bluetooth.name = "英特尔蓝牙";
  bluetooth.className = "Bluetooth";
  bluetooth.manufacturer = "Intel";
  bluetooth.instanceId = "USB\\VID_8087&PID_0026\\6&demo";
  bluetooth.hardwareIds = {"USB\\VID_8087&PID_0026&REV_0002", "USB\\VID_8087&PID_0026"};
  bluetooth.driverProvider = "Intel";
  bluetooth.driverVersion = "22.180.0.4";
  bluetooth.hasDriver = true;
  bluetooth.hasProblem = true;
  bluetooth.problemCode = kProblemDisabled;

  DeviceRecord nic;
  nic.name = "以太网控制器";
  nic.className = "Net";
  nic.instanceId = "PCI\\VEN_10EC&DEV_8168&SUBSYS_86721043&REV_15\\4&demo";
  nic.hardwareIds = {"PCI\\VEN_10EC&DEV_8168&SUBSYS_86721043&REV_15",
                     "PCI\\VEN_10EC&DEV_8168&SUBSYS_86721043"};
  nic.compatibleIds = {"PCI\\VEN_10EC&DEV_8168&REV_15", "PCI\\VEN_10EC&DEV_8168"};
  nic.hasDriver = false;
  nic.hasProblem = true;
  nic.problemCode = kProblemFailedInstall;
  nic.installState = kInstallStateFailed;

  DeviceRecord unknown;
  unknown.name = "未知 USB 设备";
  unknown.className = "Unknown";
  unknown.instanceId = "USB\\VID_ABCD&PID_0001\\5&demo";
  unknown.hardwareIds = {"USB\\VID_ABCD&PID_0001"};
  unknown.hasDriver = false;
  unknown.hasProblem = true;
  unknown.problemCode = kProblemFailedInstall;
  unknown.installState = kInstallStateFailed;

  result.devices = {keyboard, gpu, bluetooth, nic, unknown};

  UpdateCandidate intel;
  intel.index = 0;
  intel.title = "Intel - Net - 12.19.1.32";
  intel.publisher = "Intel";
  intel.hardwareId = "PCI\\VEN_8086&DEV_15B8";
  intel.date = "2024-06-01";

  UpdateCandidate realtekGeneric;
  realtekGeneric.index = 1;
  realtekGeneric.title = "Realtek - Net - 10.74.1127.2024";
  realtekGeneric.publisher = "Realtek";
  realtekGeneric.manufacturer = "Realtek";
  realtekGeneric.model = "Realtek PCIe GbE Family Controller";
  realtekGeneric.hardwareId = "PCI\\VEN_10EC&DEV_8168";
  realtekGeneric.date = "2024-11-27";
  realtekGeneric.supportUrl = "https://www.realtek.com/Download/Overview";

  UpdateCandidate realtekSpecific;
  realtekSpecific.index = 2;
  realtekSpecific.title = "Realtek PCIe GBE Family Controller";
  realtekSpecific.publisher = "Realtek Semiconductor Corp.";
  realtekSpecific.hardwareId = "PCI\\VEN_10EC&DEV_8168&SUBSYS_86721043";
  realtekSpecific.date = "2024-12-01";

  result.updates = {intel, realtekGeneric, realtekSpecific};
  return result;
}

}  // namespace devdrv

#include "devdrv/classify.hpp"

#include "devdrv/text.hpp"

#include <string>

namespace devdrv {
namespace {

const char* ProblemPhrase(std::uint32_t code) {
  switch (code) {
    case kProblemNotConfigured:
      return "设备没有正确配置";
    case 10:
      return "设备无法启动";
    case 12:
      return "没有足够的可用资源";
    case 14:
      return "需要重新启动计算机";
    case kProblemReinstall:
      return "需要重新安装驱动程序";
    case 19:
      return "注册表中的设备信息可能损坏";
    case 21:
      return "Windows 正在删除这台设备";
    case kProblemDisabled:
      return "设备已被用户禁用";
    case 24:
      return "设备不存在、工作不正常，或缺少驱动程序";
    case kProblemFailedInstall:
      return "没有为这个设备安装驱动程序";
    case 29:
      return "设备在固件中被禁用";
    case 31:
      return "设备工作不正常";
    case 32:
      return "驱动服务已被禁用";
    case 37:
      return "驱动程序初始化失败";
    case 38:
      return "驱动程序无法卸载";
    case kProblemDriverFailedLoad:
      return "驱动程序已安装但加载失败";
    case 40:
      return "驱动程序的服务项无效";
    case 43:
      return "驱动程序报告设备失败";
    case 48:
      return "驱动程序被阻止加载";
    case 52:
      return "驱动程序没有通过签名验证";
    default:
      return "设备存在问题";
  }
}

bool UnknownClass(const DeviceRecord& device) {
  return device.className.empty() || AsciiEqual(device.className, "Unknown");
}

std::string ProblemDetail(std::uint32_t code) {
  return "错误代码 " + std::to_string(code) + "：" + ProblemPhrase(code);
}

}  // namespace

bool IsDriverMissing(const DeviceRecord& device) {
  // Code 28 is Device Manager's "drivers are not installed".
  // Code 18 tells the user to reinstall the drivers.
  if (device.problemCode == kProblemFailedInstall ||
      device.problemCode == kProblemReinstall) {
    return true;
  }
  if (device.installState == kInstallStateFailed) {
    return true;
  }
  if (!device.hasDriver && device.problemCode == kProblemNotConfigured) {
    return true;
  }
  // An unknown device that is present and unhappy, with no driver key,
  // is the "Other devices" node Device Manager shows before a driver exists.
  if (!device.hasDriver && device.problemCode != 0 && UnknownClass(device)) {
    return true;
  }
  return false;
}

Classification ClassifyDevice(const DeviceRecord& device) {
  Classification result;
  result.missing = IsDriverMissing(device);
  if (result.missing) {
    result.status = "未安装驱动程序";
    if (device.problemCode != 0) {
      result.detail = ProblemDetail(device.problemCode);
    } else if (device.installState == kInstallStateFailed) {
      result.detail = "安装状态为失败，驱动程序没有装上";
    } else {
      result.detail = "没有可用的驱动程序";
    }
    return result;
  }

  result.status = "已安装";
  if (device.problemCode != 0) {
    result.detail = ProblemDetail(device.problemCode) + "。驱动程序本身已安装";
  } else {
    result.detail = "设备工作正常";
  }
  return result;
}

}  // namespace devdrv

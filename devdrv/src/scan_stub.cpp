#include "devdrv/platform.hpp"

namespace devdrv {

ScanResult ScanMachine(const ScanOptions& options, std::string& fatalError) {
  fatalError.clear();
  ScanResult result = MakeDemoScan();
  if (options.demo) {
    result.note = "演示模式：下面不是这台电脑的真实设备。";
  } else {
    result.note =
        "当前系统不是 Windows，读不到本机的设备管理器。下面用内置样例演示："
        "驱动程序已安装就显示已安装；未安装就给出 Windows 更新或厂商官网的安装建议。"
        "在 Windows 上编译运行后，会扫描这台电脑的真实设备。";
  }
  return result;
}

bool IsRunningElevated() {
  return false;
}

bool InstallOfficialUpdates(const std::vector<int>&, std::string& message) {
  message = "当前环境不能安装 Windows 驱动。请在 Windows 上以管理员身份运行 devdrv --install。";
  return false;
}

}  // namespace devdrv

#include "devdrv/classify.hpp"
#include "devdrv/console.hpp"
#include "devdrv/gui.hpp"
#include "devdrv/platform.hpp"
#include "devdrv/report.hpp"
#include "devdrv/suggest.hpp"
#include "devdrv/text.hpp"

#include <algorithm>
#include <iostream>
#include <string>
#include <vector>

#if defined(_WIN32)
#include <io.h>
#else
#include <unistd.h>
#endif

namespace {

bool StdinIsTerminal() {
#if defined(_WIN32)
  return _isatty(_fileno(stdin)) != 0;
#else
  return isatty(fileno(stdin)) != 0;
#endif
}

const char kHelp[] =
    "devdrv — 读取 Windows 设备管理器，检查驱动程序是否已安装\n"
    "\n"
    "用法：\n"
    "  devdrv                  Windows 上打开驱动安装窗口；其他系统打印样例\n"
    "  devdrv --console        在终端里打印结果，不打开窗口\n"
    "  devdrv --console --missing-only\n"
    "                         只展开未安装驱动的设备，已安装的只显示数量\n"
    "  devdrv --no-online      不访问 Windows 更新，只根据硬件 ID 建议厂商官网\n"
    "  devdrv --install        在终端里确认后安装 Windows 更新匹配到的官方驱动（需管理员）\n"
    "  devdrv --install --yes  不再逐条询问，安装全部匹配的 Windows 更新驱动\n"
    "  devdrv --demo           用内置样例演示，不读取本机，也不安装\n"
    "  devdrv --help           显示这则说明\n"
    "\n"
    "结果：\n"
    "  已安装驱动程序的设备会标成“已安装”。\n"
    "  未安装的设备会给出安装建议。自动安装只走 Windows 更新，并且需要确认。\n"
    "  厂商链接只是官方入口，程序不会从网页下载安装包。\n"
    "\n"
    "退出码：\n"
    "  0  没有缺驱动的设备，或已通过 Windows 更新安装\n"
    "  1  扫描或安装失败\n"
    "  2  扫描完成，仍有设备没有安装驱动程序\n";

devdrv::ScanOptions ParseArgs(int argc, char** argv, std::string& error) {
  devdrv::ScanOptions options;
  for (int i = 1; i < argc; ++i) {
    const std::string arg = argv[i];
    if (arg == "--help" || arg == "-h" || arg == "/?") {
      options.help = true;
    } else if (arg == "--demo") {
      options.demo = true;
    } else if (arg == "--missing-only") {
      options.missingOnly = true;
    } else if (arg == "--no-online") {
      options.searchOnline = false;
    } else if (arg == "--install") {
      options.install = true;
    } else if (arg == "--yes") {
      options.yes = true;
    } else if (arg == "--console") {
      options.console = true;
    } else {
      error = "无法识别的参数：" + arg;
      options.help = true;
    }
  }
  return options;
}

bool Confirm(const std::string& prompt) {
  devdrv::WriteOut(prompt);
  std::string line;
  if (!std::getline(std::cin, line)) {
    return false;
  }
  line = devdrv::Trim(line);
  return line == "y" || line == "Y" || line == "yes" || line == "YES" || line == "是";
}

std::vector<int> ChooseUpdates(const devdrv::ScanResult& result, bool assumeYes) {
  std::vector<int> chosen;
  for (const devdrv::DeviceRecord& device : result.devices) {
    if (!devdrv::IsDriverMissing(device)) {
      continue;
    }
    const std::vector<devdrv::DriverSuggestion> suggestions =
        devdrv::SuggestOfficialDrivers(device, result.updates, result.windowsUpdateQueried);
    for (const devdrv::DriverSuggestion& suggestion : suggestions) {
      if (!suggestion.canInstall || suggestion.updateIndex < 0) {
        continue;
      }
      if (std::find(chosen.begin(), chosen.end(), suggestion.updateIndex) != chosen.end()) {
        continue;
      }
      if (assumeYes) {
        devdrv::WriteOut("将安装：" + suggestion.title + "\n");
        chosen.push_back(suggestion.updateIndex);
        continue;
      }
      const std::string prompt =
          "\n是否为“" + device.name + "”安装官方驱动“" + suggestion.title + "”？\n"
          "继续安装即表示接受 Windows 更新中该驱动的许可协议。输入 y 确认，其他键跳过：";
      if (Confirm(prompt)) {
        chosen.push_back(suggestion.updateIndex);
      }
    }
  }
  return chosen;
}

}  // namespace

int main(int argc, char** argv) {
  devdrv::PrepareConsole();
  std::string parseError;
  const devdrv::ScanOptions options = ParseArgs(argc, argv, parseError);
  if (!parseError.empty()) {
    devdrv::WriteErr(parseError + "\n");
  }
  if (options.help) {
    devdrv::WriteOut(kHelp);
    return parseError.empty() ? 0 : 1;
  }

#if defined(_WIN32)
  if (!options.console && !options.install) {
    return devdrv::RunDriverWindow(options);
  }
#endif

  std::string fatal;
  const devdrv::ScanResult result = devdrv::ScanMachine(options, fatal);
  if (!fatal.empty()) {
    devdrv::WriteErr(fatal + "\n");
    return 1;
  }

  devdrv::WriteOut(devdrv::BuildReport(result.devices, result.updates,
                                       result.windowsUpdateQueried, options.missingOnly,
                                       result.note, result.warning));

  int missing = 0;
  for (const devdrv::DeviceRecord& device : result.devices) {
    if (devdrv::IsDriverMissing(device)) {
      ++missing;
    }
  }
  if (!options.install || missing == 0) {
    return missing == 0 ? 0 : 2;
  }
  if (!result.live) {
    devdrv::WriteErr("当前结果不是这台 Windows 电脑的设备管理器扫描，不会安装驱动。\n");
    return 2;
  }
  if (!devdrv::IsRunningElevated()) {
    devdrv::WriteErr(
        "安装驱动需要管理员权限。请以管理员身份打开终端后运行 devdrv --install。\n");
    return 2;
  }
  if (!StdinIsTerminal() && !options.yes) {
    devdrv::WriteErr(
        "当前输入不是交互终端。确认要安装全部匹配的 Windows 更新驱动时，请追加 --yes。\n");
    return 2;
  }

  const std::vector<int> chosen = ChooseUpdates(result, options.yes);
  if (chosen.empty()) {
    devdrv::WriteErr("没有选择可通过 Windows 更新安装的驱动。请按厂商官网建议手动安装。\n");
    return 2;
  }
  std::string message;
  const bool installed = devdrv::InstallOfficialUpdates(chosen, message);
  if (!message.empty()) {
    devdrv::WriteOut(message + "\n");
  }
  if (!installed) {
    return 1;
  }
  devdrv::WriteOut("请重新运行 devdrv，确认这些设备是否已变成“已安装”。\n");
  return 0;
}

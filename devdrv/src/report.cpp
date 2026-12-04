#include "devdrv/report.hpp"

#include "devdrv/classify.hpp"
#include "devdrv/suggest.hpp"
#include "devdrv/text.hpp"

#include <algorithm>
#include <sstream>

namespace devdrv {
namespace {

struct ClassLabelRow {
  const char* english;
  const char* chinese;
};

const ClassLabelRow kClassLabels[] = {
    {"Net", "网络适配器"},
    {"Display", "显示适配器"},
    {"MEDIA", "声音、视频和游戏控制器"},
    {"AudioProcessingObject", "音频处理"},
    {"Keyboard", "键盘"},
    {"Mouse", "鼠标和其他指针设备"},
    {"HIDClass", "人体学输入设备"},
    {"USB", "通用串行总线控制器"},
    {"System", "系统设备"},
    {"Computer", "计算机"},
    {"DiskDrive", "磁盘驱动器"},
    {"CDROM", "DVD/CD-ROM 驱动器"},
    {"HDC", "IDE ATA/ATAPI 控制器"},
    {"SCSIAdapter", "存储控制器"},
    {"Bluetooth", "蓝牙"},
    {"Camera", "照相机"},
    {"Image", "图像设备"},
    {"Monitor", "监视器"},
    {"Processor", "处理器"},
    {"Unknown", "其他设备"},
    {"PrintQueue", "打印队列"},
    {"Printer", "打印机"},
    {"SoftwareDevice", "软件设备"},
    {"SoftwareComponent", "软件组件"},
    {"WPD", "便携设备"},
    {"Firmware", "固件"},
    {"SecurityDevices", "安全设备"},
    {"Biometric", "生物识别设备"},
    {"Sensor", "传感器"},
    {"Volume", "存储卷"},
    {"Ports", "端口（COM 和 LPT）"},
    {"SmartCardReader", "智能卡读取器"},
    {"Extension", "扩展"},
    {"AudioEndpoint", "音频终结点"},
};

std::string ClassLabel(const std::string& name) {
  for (const ClassLabelRow& row : kClassLabels) {
    if (AsciiEqual(name, row.english)) {
      return std::string(row.chinese) + " (" + name + ")";
    }
  }
  if (name.empty()) {
    return "未分类";
  }
  return name;
}

std::string DriverLine(const DeviceRecord& device) {
  std::string line;
  if (!device.driverProvider.empty()) {
    line = device.driverProvider;
  } else if (!device.driverService.empty()) {
    line = "服务 " + device.driverService;
  } else if (device.hasDriver) {
    line = "已登记驱动程序";
  } else {
    return {};
  }
  if (!device.driverVersion.empty()) {
    line += "  版本 " + device.driverVersion;
  }
  if (!device.driverDate.empty()) {
    line += "  日期 " + device.driverDate;
  }
  if (!device.driverInf.empty()) {
    line += "  INF " + device.driverInf;
  }
  return line;
}

void AppendIds(std::ostringstream& out, const std::vector<std::string>& ids, int& shown) {
  for (const std::string& id : ids) {
    if (id.empty()) {
      continue;
    }
    if (shown == 8) {
      continue;
    }
    out << "    " << id << "\n";
    ++shown;
  }
}

void AppendDevice(std::ostringstream& out,
                  int number,
                  const DeviceRecord& device,
                  const std::vector<UpdateCandidate>& updates,
                  bool windowsUpdateQueried) {
  const Classification classification = ClassifyDevice(device);
  const char* tag = classification.missing ? "[未安装]" : "[已安装]";
  out << tag << " " << number << ". " << device.name << "\n";
  out << "    类别：" << ClassLabel(device.className) << "\n";
  out << "    状态：" << classification.status << "\n";
  out << "    说明：" << classification.detail << "\n";
  if (!device.manufacturer.empty()) {
    out << "    制造商：" << device.manufacturer << "\n";
  }
  const std::string driver = DriverLine(device);
  if (!driver.empty()) {
    out << "    " << (classification.missing ? "残留驱动记录：" : "驱动：") << driver << "\n";
  }
  if (!classification.missing) {
    out << "\n";
    return;
  }
  if (!device.instanceId.empty()) {
    out << "    设备实例：" << device.instanceId << "\n";
  }
  const int totalIds = static_cast<int>(device.hardwareIds.size() + device.compatibleIds.size());
  if (totalIds > 0) {
    out << "    硬件 ID：\n";
    int shown = 0;
    AppendIds(out, device.hardwareIds, shown);
    AppendIds(out, device.compatibleIds, shown);
    if (totalIds > shown) {
      out << "    另有 " << (totalIds - shown) << " 条 ID 未列出\n";
    }
  }

  const std::vector<DriverSuggestion> suggestions =
      SuggestOfficialDrivers(device, updates, windowsUpdateQueried);
  out << "    官方驱动建议：\n";
  int suggestionNumber = 1;
  for (const DriverSuggestion& suggestion : suggestions) {
    out << "    建议 " << suggestionNumber++ << "\n";
    out << "      来源：" << suggestion.source << "\n";
    if (!suggestion.title.empty()) {
      out << "      名称：" << suggestion.title << "\n";
    }
    if (!suggestion.publisher.empty()) {
      out << "      发布者：" << suggestion.publisher << "\n";
    }
    if (!suggestion.versionOrDate.empty()) {
      out << "      " << suggestion.versionOrDate << "\n";
    }
    if (!suggestion.hardwareId.empty()) {
      out << "      匹配的硬件 ID：" << suggestion.hardwareId << "\n";
    }
    if (!suggestion.url.empty()) {
      out << "      地址：" << suggestion.url << "\n";
    }
    out << "      " << suggestion.advice << "\n";
  }
  out << "\n";
}

}  // namespace

std::string BuildReport(const std::vector<DeviceRecord>& devices,
                        const std::vector<UpdateCandidate>& updates,
                        bool windowsUpdateQueried,
                        bool missingOnly,
                        const std::string& note,
                        const std::string& warning) {
  int installed = 0;
  int missing = 0;
  for (const DeviceRecord& device : devices) {
    if (IsDriverMissing(device)) {
      ++missing;
    } else {
      ++installed;
    }
  }

  std::vector<DeviceRecord> ordered = devices;
  std::stable_sort(ordered.begin(), ordered.end(),
                   [](const DeviceRecord& left, const DeviceRecord& right) {
                     const bool leftMissing = IsDriverMissing(left);
                     const bool rightMissing = IsDriverMissing(right);
                     if (leftMissing != rightMissing) {
                       return leftMissing && !rightMissing;
                     }
                     return left.name < right.name;
                   });

  std::ostringstream out;
  out << "设备驱动检查\n";
  out << "============\n";
  if (!note.empty()) {
    out << note << "\n";
  }
  if (!warning.empty()) {
    out << "注意：" << warning << "\n";
  }
  out << "共 " << devices.size() << " 个设备：已安装 " << installed
      << "，未安装驱动程序 " << missing << "。\n\n";

  out << "未安装驱动程序\n";
  out << "----------------\n";
  if (missing == 0) {
    out << "没有发现未安装驱动程序的设备。\n";
  } else {
    int number = 1;
    for (const DeviceRecord& device : ordered) {
      if (!IsDriverMissing(device)) {
        continue;
      }
      AppendDevice(out, number, device, updates, windowsUpdateQueried);
      ++number;
    }
  }

  if (!missingOnly) {
    out << "\n已安装驱动程序\n";
    out << "----------------\n";
    if (installed == 0) {
      out << "（无）\n";
    } else {
      int number = 1;
      for (const DeviceRecord& device : ordered) {
        if (IsDriverMissing(device)) {
          continue;
        }
        AppendDevice(out, number, device, updates, windowsUpdateQueried);
        ++number;
      }
    }
  } else if (installed > 0) {
    out << "\n另有 " << installed << " 个设备已安装驱动程序，本次未逐条列出。\n";
  }

  out << "说明：自动安装只使用 Windows 更新中的官方驱动，并且需要你确认。"
         "程序不会从网上下载未知安装包。厂商链接只作官方入口，需要你在官网自行下载。\n";
  return out.str();
}

}  // namespace devdrv

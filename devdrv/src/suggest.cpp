#include "devdrv/suggest.hpp"

#include "devdrv/text.hpp"

#include <algorithm>
#include <cctype>
#include <cstddef>
#include <string>

namespace devdrv {
namespace {

std::string CaptureHex(const std::string& text,
                       const std::string& key,
                       std::size_t length) {
  std::size_t pos = 0;
  while (pos < text.size()) {
    pos = text.find(key, pos);
    if (pos == std::string::npos) {
      return {};
    }
    const std::size_t start = pos + key.size();
    if (start + length <= text.size()) {
      bool hex = true;
      for (std::size_t i = 0; i < length; ++i) {
        if (!std::isxdigit(static_cast<unsigned char>(text[start + i]))) {
          hex = false;
          break;
        }
      }
      const bool boundary = start + length == text.size() ||
                            !std::isxdigit(static_cast<unsigned char>(
                                text[start + length]));
      if (hex && boundary) {
        return text.substr(start, length);
      }
    }
    pos = start;
  }
  return {};
}

const Vendor kPciVendors[] = {
    {"8086", "Intel", "https://www.intel.com/content/www/us/en/download-center/home.html", nullptr},
    {"8087", "Intel", "https://www.intel.com/content/www/us/en/download-center/home.html", nullptr},
    {"10DE", "NVIDIA", "https://www.nvidia.com/Download/index.aspx", nullptr},
    {"1002", "AMD", "https://www.amd.com/en/support", nullptr},
    {"1022", "AMD", "https://www.amd.com/en/support", nullptr},
    {"10EC", "Realtek", "https://www.realtek.com/Download/Overview", nullptr},
    {"14E4", "Broadcom", "https://www.broadcom.com/support", nullptr},
    {"14C3", "MediaTek", "https://www.mediatek.com/support", nullptr},
    {"168C", "Qualcomm Atheros", "https://www.qualcomm.com/support", nullptr},
    {"1969", "Qualcomm Atheros", "https://www.qualcomm.com/support", nullptr},
    {"17CB", "Qualcomm", "https://www.qualcomm.com/support", nullptr},
    {"1B21", "ASMedia", "https://www.asmedia.com.tw/support", nullptr},
    {"1106", "VIA", "https://www.viatech.com/en/support/", nullptr},
    {"1912", "Renesas", "https://www.renesas.com/support", nullptr},
    {"1033", "NEC / Renesas", "https://www.renesas.com/support", nullptr},
    {"15B3", "NVIDIA Networking", "https://network.nvidia.com/support/", nullptr},
    {"11AB", "Marvell", "https://www.marvell.com/support.html", nullptr},
    {"1B4B", "Marvell", "https://www.marvell.com/support.html", nullptr},
    {"1000", "Broadcom", "https://www.broadcom.com/support", nullptr},
    {"1077", "Marvell", "https://www.marvell.com/support.html", nullptr},
    {"10B5", "Broadcom", "https://www.broadcom.com/support", nullptr},
    {"104C", "Texas Instruments", "https://www.ti.com/support-quality/support.html", nullptr},
    {"197B", "JMicron", "https://www.jmicron.com", nullptr},
    {"126F", "Silicon Motion", "https://www.siliconmotion.com/company/support", nullptr},
    {"1102", "Creative", "https://support.creative.com", nullptr},
    {"13F6", "C-Media", "https://www.cmedia.com.tw/", nullptr},
    {"14F1", "Conexant / Synaptics", "https://www.synaptics.com/company/support", nullptr},
    {"144D", "Samsung", "https://www.samsung.com/support", nullptr},
    {"1028", "Dell", "https://www.dell.com/support/home", nullptr},
    {"103C", "HP", "https://support.hp.com", nullptr},
    {"17AA", "Lenovo", "https://pcsupport.lenovo.com", nullptr},
    {"1043", "ASUS", "https://www.asus.com/support/download-center/", nullptr},
    {"1025", "Acer", "https://www.acer.com/support", nullptr},
    {"1458", "Gigabyte", "https://www.gigabyte.com/Support", nullptr},
    {"1462", "MSI", "https://www.msi.com/support/download", nullptr},
    {"1849", "ASRock", "https://www.asrock.com/support/index.asp", nullptr},
    {"1179", "Dynabook / Toshiba", "https://support.dynabook.com", nullptr},
    {"1014", "IBM", "https://www.ibm.com/support", nullptr},
    {"1A03", "ASPEED", "https://www.aspeedtech.com/support.php", nullptr},
    {"1AF4", "Red Hat", "https://github.com/virtio-win/kvm-guest-drivers-windows/releases",
     "建议安装 Red Hat 官方 virtio-win 驱动，不要使用第三方驱动包。"},
    {"1B36", "Red Hat", "https://github.com/virtio-win/kvm-guest-drivers-windows/releases",
     "建议安装 Red Hat 官方 virtio-win 驱动，不要使用第三方驱动包。"},
    {"80EE", "VirtualBox", "https://www.virtualbox.org/wiki/Downloads",
     "建议安装 VirtualBox 官方增强功能（Guest Additions），不要安装来路不明的显卡驱动。"},
    {"15AD", "VMware", "https://support.broadcom.com/",
     "建议安装 VMware 官方 VMware Tools，不要使用第三方驱动站。"},
    {"1414", "Microsoft", "https://support.microsoft.com",
     "建议通过 Windows 更新安装微软官方驱动，不要到第三方网站下载。"},
    {"1234", "QEMU", "https://github.com/virtio-win/kvm-guest-drivers-windows/releases",
     "建议安装虚拟机官方增强工具。QEMU/KVM 请使用 virtio-win，不要安装第三方驱动包。"},
    {"5853", "Xen", "https://wiki.xenproject.org/wiki/Xen_Windows_PV_Drivers",
     "建议安装 Xen 官方 Windows PV 驱动，不要安装来路不明的驱动。"},
    {"1180", "Ricoh", "",
     "建议到笔记本制造商官网下载 Ricoh 读卡器的官方驱动，不要使用第三方驱动包。"},
};

const Vendor kUsbVendors[] = {
    {"045E", "Microsoft", "https://support.microsoft.com",
     "建议通过 Windows 更新安装微软官方驱动，不要到第三方网站下载。"},
    {"046D", "Logitech", "https://support.logi.com", nullptr},
    {"0BDA", "Realtek", "https://www.realtek.com/Download/Overview", nullptr},
    {"0B05", "ASUS", "https://www.asus.com/support/download-center/", nullptr},
    {"04E8", "Samsung", "https://www.samsung.com/support", nullptr},
    {"05AC", "Apple", "https://support.apple.com", nullptr},
    {"0A5C", "Broadcom", "https://www.broadcom.com/support", nullptr},
    {"0CF3", "Qualcomm Atheros", "https://www.qualcomm.com/support", nullptr},
    {"8087", "Intel", "https://www.intel.com/content/www/us/en/download-center/home.html", nullptr},
    {"174C", "ASMedia", "https://www.asmedia.com.tw/support", nullptr},
    {"2109", "VIA Labs", "https://www.via-labs.com/driver.php", nullptr},
    {"0E8D", "MediaTek", "https://www.mediatek.com/support", nullptr},
    {"148F", "MediaTek", "https://www.mediatek.com/support", nullptr},
    {"06CB", "Synaptics", "https://www.synaptics.com/company/support", nullptr},
    {"17EF", "Lenovo", "https://pcsupport.lenovo.com", nullptr},
    {"413C", "Dell", "https://www.dell.com/support/home", nullptr},
    {"03F0", "HP", "https://support.hp.com", nullptr},
    {"0403", "FTDI", "https://ftdichip.com/drivers/", nullptr},
    {"0B95", "ASIX", "https://www.asix.com.tw/en/support/download", nullptr},
    {"2357", "TP-Link", "https://www.tp-link.com/support/", nullptr},
    {"05E3", "Genesys Logic", "https://www.genesyslogic.com.tw/en/support", nullptr},
    {"0BC2", "Seagate", "https://www.seagate.com/support/", nullptr},
    {"1058", "Western Digital", "https://support.wdc.com", nullptr},
    {"18D1", "Google", "https://support.google.com", nullptr},
    {"12D1", "Huawei", "https://consumer.huawei.com/support/", nullptr},
    {"2717", "Xiaomi", "https://www.mi.com/global/support/", nullptr},
    {"054C", "Sony", "https://www.sony.com/electronics/support", nullptr},
    {"0424", "Microchip", "https://www.microchip.com/en-us/support", nullptr},
    {"04B4", "Infineon (Cypress)", "https://www.infineon.com/support", nullptr},
    {"1D6B", "Linux Foundation", "",
     "这是标准 USB 根集线器或虚拟设备。建议使用 Windows 自带驱动，不要另外安装第三方驱动。"},
    {"13D3", "AzureWave", "",
     "这通常是笔记本里的无线网卡模组。建议优先采用兼容 ID 对应的芯片厂商驱动，或到笔记本制造商官网下载。"},
    {"04F2", "Chicony", "",
     "建议到笔记本或摄像头制造商官网下载官方驱动，不要使用第三方驱动包。"},
};

const Vendor* FindVendor(const Vendor* table, std::size_t count, const std::string& vendorId) {
  const std::string id = AsciiUpper(Trim(vendorId));
  if (id.empty()) {
    return nullptr;
  }
  for (std::size_t i = 0; i < count; ++i) {
    if (id == table[i].id) {
      return &table[i];
    }
  }
  return nullptr;
}

int ScoreOne(const std::string& deviceId, const std::string& updateId, bool hardwareList) {
  if (deviceId.empty() || updateId.empty()) {
    return 0;
  }
  if (deviceId == updateId) {
    return (hardwareList ? 300 : 200) + static_cast<int>(updateId.size());
  }
  // A shorter ID matches only when it names a device (DEV_ or PID_) and ends
  // on a hardware-id boundary. A vendor-only prefix must not match every device.
  if (updateId.size() < deviceId.size() &&
      deviceId.compare(0, updateId.size(), updateId) == 0) {
    const char next = deviceId[updateId.size()];
    const bool boundary = next == '&' || next == '\\';
    const bool specific = updateId.find("DEV_") != std::string::npos ||
                          updateId.find("PID_") != std::string::npos;
    if (boundary && specific) {
      return (hardwareList ? 100 : 50) + static_cast<int>(updateId.size());
    }
  }
  return 0;
}

int MatchScore(const DeviceRecord& device, const std::string& updateHardwareId) {
  const std::string updateId = AsciiUpper(Trim(updateHardwareId));
  int best = 0;
  for (const std::string& id : device.hardwareIds) {
    best = std::max(best, ScoreOne(AsciiUpper(Trim(id)), updateId, true));
  }
  for (const std::string& id : device.compatibleIds) {
    best = std::max(best, ScoreOne(AsciiUpper(Trim(id)), updateId, false));
  }
  return best;
}

const UpdateCandidate* FindUpdate(const std::vector<UpdateCandidate>& updates, int index) {
  for (const UpdateCandidate& update : updates) {
    if (update.index == index) {
      return &update;
    }
  }
  return nullptr;
}

DriverSuggestion MakeVendorSuggestion(const Vendor& vendor,
                                      SuggestionKind kind,
                                      const char* source) {
  DriverSuggestion suggestion;
  suggestion.kind = kind;
  suggestion.source = source;
  suggestion.title = vendor.name;
  suggestion.publisher = vendor.name;
  suggestion.url = vendor.url == nullptr ? "" : vendor.url;
  suggestion.canInstall = false;
  if (vendor.note != nullptr && vendor.note[0] != '\0') {
    suggestion.advice = vendor.note;
  } else if (suggestion.url.empty()) {
    suggestion.advice = std::string("建议安装 ") + vendor.name +
                        " 的官方驱动。请到该厂商的支持页面按硬件 ID 查询后手动安装，不要使用第三方驱动打包工具。";
  } else {
    suggestion.advice = std::string("建议安装。请打开 ") + vendor.name +
                        " 的官方页面，按硬件 ID 下载对应驱动并手动安装，不要使用第三方驱动打包工具。";
  }
  return suggestion;
}

}  // namespace

HardwareIdentity ParseHardwareId(const std::string& hardwareId) {
  HardwareIdentity identity;
  const std::string text = AsciiUpper(Trim(hardwareId));
  const std::size_t slash = text.find('\\');
  if (slash != std::string::npos) {
    identity.bus = text.substr(0, slash);
  }
  identity.vendorId = CaptureHex(text, "VEN_", 4);
  if (identity.vendorId.empty()) {
    identity.vendorId = CaptureHex(text, "VID_", 4);
  }
  identity.deviceId = CaptureHex(text, "DEV_", 4);
  if (identity.deviceId.empty()) {
    identity.deviceId = CaptureHex(text, "PID_", 4);
  }
  const std::string subsystem = CaptureHex(text, "SUBSYS_", 8);
  if (subsystem.size() == 8) {
    identity.subsystemVendorId = subsystem.substr(4, 4);
  }
  identity.usbStyle = text.find("VID_") != std::string::npos || identity.bus == "USB" ||
                      identity.bus == "HID";
  return identity;
}

const Vendor* LookupPciVendor(const std::string& vendorId) {
  return FindVendor(kPciVendors, sizeof(kPciVendors) / sizeof(kPciVendors[0]), vendorId);
}

const Vendor* LookupUsbVendor(const std::string& vendorId) {
  return FindVendor(kUsbVendors, sizeof(kUsbVendors) / sizeof(kUsbVendors[0]), vendorId);
}

std::vector<DriverSuggestion> SuggestOfficialDrivers(
    const DeviceRecord& device,
    const std::vector<UpdateCandidate>& updates,
    bool windowsUpdateQueried) {
  struct Ranked {
    int score = 0;
    int index = -1;
  };
  std::vector<Ranked> ranked;
  for (const UpdateCandidate& update : updates) {
    const int score = MatchScore(device, update.hardwareId);
    if (score > 0 && update.index >= 0) {
      ranked.push_back(Ranked{score, update.index});
    }
  }
  std::sort(ranked.begin(), ranked.end(), [](const Ranked& left, const Ranked& right) {
    if (left.score != right.score) {
      return left.score > right.score;
    }
    return left.index < right.index;
  });
  if (ranked.size() > 3) {
    ranked.resize(3);
  }

  std::vector<DriverSuggestion> suggestions;
  for (const Ranked& rank : ranked) {
    const UpdateCandidate* update = FindUpdate(updates, rank.index);
    if (update == nullptr) {
      continue;
    }
    DriverSuggestion suggestion;
    suggestion.kind = SuggestionKind::WindowsUpdate;
    suggestion.source = "Windows 更新";
    if (!update->title.empty()) {
      suggestion.title = update->title;
    } else if (!update->model.empty()) {
      suggestion.title = update->model;
    } else {
      suggestion.title = "Windows 更新中的驱动程序";
    }
    suggestion.publisher = !update->publisher.empty() ? update->publisher : update->manufacturer;
    if (!update->date.empty()) {
      suggestion.versionOrDate = "驱动日期：" + update->date;
    }
    suggestion.hardwareId = AsciiUpper(Trim(update->hardwareId));
    suggestion.url = update->supportUrl;
    suggestion.advice = "建议安装。这是 Windows 更新提供的官方驱动，确认后可以由本程序安装，不会从第三方网站下载。";
    suggestion.canInstall = true;
    suggestion.updateIndex = update->index;
    suggestion.score = rank.score;
    suggestions.push_back(suggestion);
  }

  const Vendor* chip = nullptr;
  const Vendor* board = nullptr;
  const auto consider = [&chip, &board](const std::string& raw) {
    const HardwareIdentity identity = ParseHardwareId(raw);
    if (chip == nullptr && !identity.vendorId.empty()) {
      chip = identity.usbStyle ? LookupUsbVendor(identity.vendorId)
                               : LookupPciVendor(identity.vendorId);
    }
    if (board == nullptr && !identity.subsystemVendorId.empty() &&
        identity.subsystemVendorId != identity.vendorId) {
      board = LookupPciVendor(identity.subsystemVendorId);
    }
  };
  for (const std::string& id : device.hardwareIds) {
    consider(id);
  }
  for (const std::string& id : device.compatibleIds) {
    consider(id);
  }
  if (board != nullptr && chip != nullptr && std::string(board->id) == chip->id) {
    board = nullptr;
  }
  if (chip != nullptr) {
    suggestions.push_back(MakeVendorSuggestion(*chip, SuggestionKind::ChipVendor, "芯片厂商官网"));
  }
  if (board != nullptr) {
    suggestions.push_back(
        MakeVendorSuggestion(*board, SuggestionKind::BoardVendor, "整机或板卡厂商官网"));
  }

  if (suggestions.empty()) {
    DriverSuggestion suggestion;
    suggestion.kind = SuggestionKind::ManualLookup;
    suggestion.source = "需手动查询";
    suggestion.title = "没有匹配到可自动确定的官方驱动";
    suggestion.canInstall = false;
    if (windowsUpdateQueried) {
      suggestion.advice =
          "建议安装官方驱动，但 Windows 更新里没有与这些硬件 ID 对应的项目，内置厂商表也认不出这个厂商。"
          "请把硬件 ID 交给电脑制造商的官方支持页面查询，不要安装来路不明的驱动。";
    } else {
      suggestion.advice =
          "建议先联网后重新运行本程序，让它查询 Windows 更新。"
          "也可以把硬件 ID 交给电脑制造商的官方支持页面查询，不要安装来路不明的驱动。";
    }
    suggestions.push_back(suggestion);
  }
  return suggestions;
}

}  // namespace devdrv

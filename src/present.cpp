#include "present.h"

#include <cmath>
#include <cstdio>
#include <string>

namespace {

bool IsPlaceholder(const std::string& text) {
    std::string folded;
    folded.reserve(text.size());
    for (unsigned char c : text) {
        if (c == ' ' || c == '\t') {
            continue;
        }
        if (c >= 'A' && c <= 'Z') {
            folded.push_back(static_cast<char>(c - 'A' + 'a'));
        } else {
            folded.push_back(static_cast<char>(c));
        }
    }
    static const char* kPlaceholders[] = {
        "",
        "unknown",
        "notspecified",
        "notavailable",
        "n/a",
        "na",
        "none",
        "undefined",
        "notprovided",
        "defaultstring",
        "tobefilledbyo.e.m.",
        "oem",
        "o.e.m.",
        "nodimm",
        "notinstalled",
        "empty",
        "manufacturer",
        "partnum",
        "serialnum",
        "assettag",
        nullptr,
    };
    for (int i = 0; kPlaceholders[i] != nullptr; ++i) {
        if (folded == kPlaceholders[i]) {
            return true;
        }
    }
    return false;
}

std::string Field(const std::string& text, bool installed) {
    if (IsPlaceholder(text)) {
        return installed ? "未知" : "未安装";
    }
    return text;
}

std::string Missing(bool installed) { return installed ? "未知" : "未安装"; }

std::string NamedOrMissing(const char* name, bool installed) {
    if (name == nullptr || name[0] == '\0' || std::string(name) == "Unknown" || std::string(name) == "Other") {
        return Missing(installed);
    }
    return name;
}

std::string FormatSpeed(uint32_t mt) {
    if (mt == 0) {
        return {};
    }
    return std::to_string(mt) + " MT/s";
}

std::string FormatWidth(uint16_t bits) {
    if (bits == 0 || bits == 0xFFFF) {
        return "未知";
    }
    return std::to_string(bits) + " bit";
}

std::string FormatVoltage(uint16_t mv) {
    if (mv == 0 || mv == 0xFFFF) {
        return {};
    }
    char buf[32];
    std::snprintf(buf, sizeof(buf), "%.2f V", static_cast<double>(mv) / 1000.0);
    return buf;
}

std::string FormatHandle(uint16_t handle) {
    char buf[16];
    std::snprintf(buf, sizeof(buf), "0x%04X", handle);
    return buf;
}

const char* ArrayLocationText(uint8_t location) {
    switch (location) {
        case 0x01: return "其他";
        case 0x03: return "主板";
        case 0x04: return "ISA 扩展卡";
        case 0x05: return "EISA 扩展卡";
        case 0x06: return "PCI 扩展卡";
        case 0x07: return "MCA 扩展卡";
        case 0x08: return "PCMCIA 扩展卡";
        case 0x09: return "专用扩展卡";
        case 0x0A: return "NuBus";
        case 0xA4: return "CXL 扩展卡";
        default: return "未知";
    }
}

const char* ArrayUseText(uint8_t use) {
    switch (use) {
        case 0x01: return "其他";
        case 0x03: return "系统内存";
        case 0x04: return "显存";
        case 0x05: return "闪存";
        case 0x06: return "非易失内存";
        case 0x07: return "缓存";
        default: return "未知";
    }
}

const char* EccText(uint8_t correction) {
    switch (correction) {
        case 0x01: return "其他";
        case 0x03: return "无";
        case 0x04: return "奇偶校验";
        case 0x05: return "单比特 ECC";
        case 0x06: return "多比特 ECC";
        case 0x07: return "CRC";
        default: return "未知";
    }
}

const MemoryArrayInfo* FindArray(const SmbiosInfo& info, uint16_t handle) {
    for (const MemoryArrayInfo& array : info.arrays) {
        if (array.handle == handle) {
            return &array;
        }
    }
    return nullptr;
}

std::string SlotPosition(const MemoryDeviceInfo& dev, int index) {
    if (!IsPlaceholder(dev.locator)) {
        return dev.locator;
    }
    if (!IsPlaceholder(dev.bank)) {
        return dev.bank;
    }
    return "插槽 " + std::to_string(index);
}

void AddLine(std::string& out, const std::string& key, const std::string& value) {
    out += key;
    out += ": ";
    out += value;
    out += "\n";
}

std::string SpeedCell(const MemoryDeviceInfo& dev) {
    if (!dev.installed) {
        return "未安装";
    }
    if (dev.configuredSpeedMt != 0) {
        return FormatSpeed(dev.configuredSpeedMt);
    }
    if (dev.speedMt != 0) {
        return FormatSpeed(dev.speedMt);
    }
    return "未知";
}

std::string CapacityCell(const MemoryDeviceInfo& dev) {
    if (!dev.installed) {
        return "未安装";
    }
    if (dev.sizeUnknown || dev.sizeBytes == 0) {
        return "未知";
    }
    return FormatBytes(dev.sizeBytes);
}

uint64_t SumModuleBytes(const SmbiosInfo& info) {
    uint64_t sum = 0;
    for (const MemoryDeviceInfo& dev : info.devices) {
        if (dev.installed && !dev.sizeUnknown) {
            sum += dev.sizeBytes;
        }
    }
    return sum;
}

uint64_t SumMaxCapacity(const SmbiosInfo& info) {
    uint64_t sum = 0;
    for (const MemoryArrayInfo& array : info.arrays) {
        sum += array.maxCapacityBytes;
    }
    return sum;
}

}  // namespace

std::string FormatBytes(uint64_t bytes) {
    struct Unit {
        uint64_t size;
        const char* name;
    };
    const Unit units[] = {
        {1024ull << 30, "TB"},
        {1024ull << 20, "GB"},
        {1024ull << 10, "MB"},
        {1024ull, "KB"},
    };
    for (const Unit& unit : units) {
        if (bytes < unit.size) {
            continue;
        }
        const double value = static_cast<double>(bytes) / static_cast<double>(unit.size);
        char buf[64];
        if (value >= 10.0 || std::fabs(value - std::round(value)) < 0.05) {
            std::snprintf(buf, sizeof(buf), "%.0f %s", value, unit.name);
        } else {
            std::snprintf(buf, sizeof(buf), "%.1f %s", value, unit.name);
        }
        return buf;
    }
    return std::to_string(bytes) + " B";
}

std::string BuildSummary(const SummaryInput& input) {
    std::string text = "内存条合计 " + FormatBytes(input.moduleBytes);
    text += "  ·  插槽 " + std::to_string(input.installed) + "/" + std::to_string(input.slots);
    text += "（空槽 " + std::to_string(input.empty) + "）";
    if (input.hasFirmwareInstalled) {
        text += "  ·  固件已安装 " + FormatBytes(input.firmwareInstalledBytes);
    }
    if (input.commitLimit != 0) {
        text += "  ·  提交上限 " + FormatBytes(input.commitLimit);
    }
    if (input.maxCapacity != 0) {
        text += "  ·  最大容量 " + FormatBytes(input.maxCapacity);
    }
    return text;
}

std::vector<SlotView> BuildSlots(const SmbiosInfo& info) {
    std::vector<SlotView> rows;
    rows.reserve(info.devices.size());
    int index = 1;
    for (const MemoryDeviceInfo& dev : info.devices) {
        SlotView row;
        row.installed = dev.installed;
        const bool on = dev.installed;
        row.cells[0] = SlotPosition(dev, index);
        row.cells[1] = on ? Field(dev.manufacturer, true) : "未安装";
        row.cells[2] = CapacityCell(dev);
        row.cells[3] = on ? NamedOrMissing(MemoryTypeName(dev.memoryType), true) : "未安装";
        row.cells[4] = SpeedCell(dev);
        row.cells[5] = on ? NamedOrMissing(FormFactorName(dev.formFactor), true) : "未安装";
        row.cells[6] = on ? Field(dev.partNumber, true) : "未安装";
        row.cells[7] = on ? Field(dev.serial, true) : "未安装";

        std::string detail;
        AddLine(detail, "状态", on ? "已安装" : "未安装");
        AddLine(detail, "位置", row.cells[0]);
        AddLine(detail, "银行", Field(dev.bank, true));
        AddLine(detail, "品牌", row.cells[1]);
        AddLine(detail, "容量", row.cells[2]);
        AddLine(detail, "类型", row.cells[3]);
        if (on && dev.configuredSpeedMt != 0 && dev.speedMt != 0 && dev.configuredSpeedMt != dev.speedMt) {
            AddLine(detail, "速率", FormatSpeed(dev.configuredSpeedMt));
            AddLine(detail, "标称速率", FormatSpeed(dev.speedMt));
        } else {
            AddLine(detail, "速率", row.cells[4]);
        }
        AddLine(detail, "外形", row.cells[5]);
        if (on) {
            const char* kind = ModuleKindName(dev.typeDetail);
            if (kind[0] != '\0') {
                AddLine(detail, "模块", kind);
            }
            AddLine(detail, "数据宽度", FormatWidth(dev.dataWidth));
            AddLine(detail, "总宽度", FormatWidth(dev.totalWidth));
            const std::string voltage = FormatVoltage(dev.configuredVoltageMv);
            if (!voltage.empty()) {
                AddLine(detail, "配置电压", voltage);
            }
        }
        AddLine(detail, "部件号", row.cells[6]);
        AddLine(detail, "序列号", row.cells[7]);
        if (on) {
            AddLine(detail, "资产标签", Field(dev.assetTag, true));
            if (dev.rank != 0) {
                AddLine(detail, "秩", std::to_string(dev.rank));
            }
            const char* tech = MemoryTechnologyName(dev.technology);
            if (tech[0] != '\0') {
                AddLine(detail, "技术", tech);
            }
        }
        const MemoryArrayInfo* array = FindArray(info, dev.arrayHandle);
        if (array != nullptr) {
            AddLine(detail, "阵列位置", ArrayLocationText(array->location));
            AddLine(detail, "纠错", EccText(array->errorCorrection));
        }
        AddLine(detail, "SMBIOS 句柄", FormatHandle(dev.handle));
        row.detail = detail;
        rows.push_back(row);
        ++index;
    }
    return rows;
}

std::string BuildExportText(const ExportInput& input, const SmbiosInfo& info) {
    const uint64_t used = input.totalPhys >= input.availPhys ? input.totalPhys - input.availPhys : 0;
    const auto slots = BuildSlots(info);
    int installed = 0;
    for (const SlotView& slot : slots) {
        if (slot.installed) {
            ++installed;
        }
    }
    SummaryInput summary;
    summary.moduleBytes = SumModuleBytes(info);
    summary.slots = static_cast<int>(slots.size());
    summary.installed = installed;
    summary.empty = summary.slots - installed;
    summary.hasFirmwareInstalled = input.hasFirmwareInstalled;
    summary.firmwareInstalledBytes = input.firmwareInstalledBytes;
    summary.commitLimit = input.commitLimit;
    summary.maxCapacity = SumMaxCapacity(info);

    std::string out;
    out += "meminfo 内存信息\n";
    out += "作者: ";
    out += kAuthor;
    out += "\n日期: ";
    out += kAboutDate;
    out += "\n导出时间: ";
    out += input.when;
    out += "\n\n【内存概览】\n";
    AddLine(out, "物理内存总量", FormatBytes(input.totalPhys));
    AddLine(out, "已用物理内存", FormatBytes(used));
    AddLine(out, "可用物理内存", FormatBytes(input.availPhys));
    AddLine(out, "使用率", std::to_string(input.loadPercent) + "%");
    AddLine(out, "提交上限", FormatBytes(input.commitLimit));
    AddLine(out, "可提交", FormatBytes(input.commitAvail));
    AddLine(out, "进程虚拟地址空间", FormatBytes(input.virtualTotal));
    AddLine(out, "可用虚拟地址空间", FormatBytes(input.virtualAvail));
    if (input.hasFirmwareInstalled) {
        AddLine(out, "固件已安装", FormatBytes(input.firmwareInstalledBytes));
    }
    AddLine(out, "内存条合计", FormatBytes(summary.moduleBytes));
    AddLine(out, "插槽", std::to_string(summary.installed) + "/" + std::to_string(summary.slots) +
                       "（空槽 " + std::to_string(summary.empty) + "）");
    if (summary.maxCapacity != 0) {
        AddLine(out, "最大容量", FormatBytes(summary.maxCapacity));
    }
    if (info.major != 0 || info.minor != 0) {
        AddLine(out, "SMBIOS", std::to_string(info.major) + "." + std::to_string(info.minor));
    }
    out += BuildSummary(summary);
    out += "\n";
    if (!input.warning.empty()) {
        out += input.warning;
        out += "\n";
    }
    out += "说明: 操作系统可见物理内存与内存条标称容量可能因硬件保留而不一致。\n";

    out += "\n【内存阵列】\n";
    if (info.arrays.empty()) {
        out += "（没有内存阵列记录）\n";
    }
    for (const MemoryArrayInfo& array : info.arrays) {
        out += "句柄 ";
        out += FormatHandle(array.handle);
        out += "  位置 ";
        out += ArrayLocationText(array.location);
        out += "  用途 ";
        out += ArrayUseText(array.use);
        out += "  纠错 ";
        out += EccText(array.errorCorrection);
        out += "  最大容量 ";
        out += array.maxCapacityBytes == 0 ? "未知" : FormatBytes(array.maxCapacityBytes);
        out += "  设备数 ";
        out += std::to_string(array.deviceCount);
        out += "\n";
    }

    out += "\n【内存插槽】\n";
    if (slots.empty()) {
        out += "（没有内存插槽记录）\n";
    }
    int index = 1;
    for (const SlotView& slot : slots) {
        out += std::to_string(index);
        out += ". ";
        out += slot.cells[0];
        out += "\n";
        out += slot.detail;
        out += "\n";
        ++index;
    }
    return out;
}

#include "smbios.h"

namespace {

uint16_t ReadU16(const uint8_t* p) {
    return static_cast<uint16_t>(p[0] | (static_cast<uint16_t>(p[1]) << 8));
}

uint32_t ReadU32(const uint8_t* p) {
    return static_cast<uint32_t>(p[0]) | (static_cast<uint32_t>(p[1]) << 8) |
           (static_cast<uint32_t>(p[2]) << 16) | (static_cast<uint32_t>(p[3]) << 24);
}

uint64_t ReadU64(const uint8_t* p) {
    return static_cast<uint64_t>(ReadU32(p)) |
           (static_cast<uint64_t>(ReadU32(p + 4)) << 32);
}

std::string CleanText(const uint8_t* begin, const uint8_t* end) {
    while (begin < end && (*begin == ' ' || *begin == '\t')) {
        ++begin;
    }
    while (end > begin && (end[-1] == ' ' || end[-1] == '\t' || end[-1] == '\r' || end[-1] == '\n')) {
        --end;
    }
    std::string out;
    out.reserve(static_cast<size_t>(end - begin));
    for (const uint8_t* p = begin; p != end; ++p) {
        if (*p >= 32 && *p != 127) {
            out.push_back(static_cast<char>(*p));
        }
    }
    return out;
}

std::string GetString(const uint8_t* area, const uint8_t* end, uint8_t index) {
    if (index == 0 || area >= end) {
        return {};
    }
    const uint8_t* p = area;
    uint8_t current = 1;
    while (current < index) {
        while (p < end && *p != 0) {
            ++p;
        }
        if (p >= end) {
            return {};
        }
        ++p;
        if (p >= end || *p == 0) {
            return {};
        }
        ++current;
    }
    const uint8_t* start = p;
    while (p < end && *p != 0) {
        ++p;
    }
    return CleanText(start, p);
}

const uint8_t* NextStructure(const uint8_t* formattedEnd, const uint8_t* end) {
    const uint8_t* q = formattedEnd;
    while (q + 1 < end && !(q[0] == 0 && q[1] == 0)) {
        ++q;
    }
    if (q + 2 > end) {
        return end;
    }
    return q + 2;
}

void ParseArray(const uint8_t* p, uint8_t length, uint16_t handle, MemoryArrayInfo& out) {
    out.handle = handle;
    if (length >= 0x05) {
        out.location = p[0x04];
    }
    if (length >= 0x06) {
        out.use = p[0x05];
    }
    if (length >= 0x07) {
        out.errorCorrection = p[0x06];
    }
    uint32_t maxKb = 0;
    if (length >= 0x0B) {
        maxKb = ReadU32(p + 0x07);
    }
    if (length >= 0x0F) {
        out.deviceCount = ReadU16(p + 0x0D);
    }
    if (maxKb == 0x80000000u && length >= 0x17) {
        out.maxCapacityBytes = ReadU64(p + 0x0F);
    } else if (maxKb != 0 && maxKb != 0x80000000u) {
        out.maxCapacityBytes = static_cast<uint64_t>(maxKb) * 1024ull;
    }
}

void ParseDevice(const uint8_t* p, uint8_t length, uint16_t handle, const uint8_t* strings,
                 const uint8_t* stringsEnd, MemoryDeviceInfo& dev) {
    dev.handle = handle;
    if (length >= 0x06) {
        dev.arrayHandle = ReadU16(p + 0x04);
    }
    if (length >= 0x0A) {
        dev.totalWidth = ReadU16(p + 0x08);
    }
    if (length >= 0x0C) {
        dev.dataWidth = ReadU16(p + 0x0A);
    }

    bool hasSize = false;
    uint16_t size = 0;
    if (length >= 0x0E) {
        size = ReadU16(p + 0x0C);
        hasSize = true;
    }
    if (length >= 0x0F) {
        dev.formFactor = p[0x0E];
    }
    uint8_t locatorIdx = 0;
    uint8_t bankIdx = 0;
    uint8_t mfgIdx = 0;
    uint8_t serialIdx = 0;
    uint8_t assetIdx = 0;
    uint8_t partIdx = 0;
    if (length >= 0x11) {
        locatorIdx = p[0x10];
    }
    if (length >= 0x12) {
        bankIdx = p[0x11];
    }
    if (length >= 0x13) {
        dev.memoryType = p[0x12];
    }
    if (length >= 0x15) {
        dev.typeDetail = ReadU16(p + 0x13);
    }
    if (length >= 0x17) {
        dev.speedMt = ReadU16(p + 0x15);
    }
    if (length >= 0x18) {
        mfgIdx = p[0x17];
    }
    if (length >= 0x19) {
        serialIdx = p[0x18];
    }
    if (length >= 0x1A) {
        assetIdx = p[0x19];
    }
    if (length >= 0x1B) {
        partIdx = p[0x1A];
    }
    if (length >= 0x1C) {
        dev.rank = static_cast<uint8_t>(p[0x1B] & 0x0F);
    }
    uint32_t extSize = 0;
    if (length >= 0x20) {
        extSize = ReadU32(p + 0x1C);
    }
    if (length >= 0x22) {
        dev.configuredSpeedMt = ReadU16(p + 0x20);
    }
    if (length >= 0x28) {
        dev.minVoltageMv = ReadU16(p + 0x22);
        dev.maxVoltageMv = ReadU16(p + 0x24);
        dev.configuredVoltageMv = ReadU16(p + 0x26);
    }
    if (length >= 0x29) {
        dev.technology = p[0x28];
    }
    if (length >= 0x58 && dev.speedMt == 0xFFFFu) {
        dev.speedMt = ReadU32(p + 0x54);
    }
    if (length >= 0x5C && dev.configuredSpeedMt == 0xFFFFu) {
        dev.configuredSpeedMt = ReadU32(p + 0x58);
    }
    if (dev.speedMt == 0xFFFFu) {
        dev.speedMt = 0;
    }
    if (dev.configuredSpeedMt == 0xFFFFu) {
        dev.configuredSpeedMt = 0;
    }

    if (!hasSize || size == 0) {
        dev.installed = false;
        dev.sizeBytes = 0;
    } else if (size == 0xFFFF) {
        dev.installed = true;
        dev.sizeUnknown = true;
    } else if (size == 0x7FFF) {
        dev.installed = true;
        dev.sizeBytes = static_cast<uint64_t>(extSize & 0x7FFFFFFFu) * 1024ull * 1024ull;
    } else if ((size & 0x8000) != 0) {
        dev.installed = true;
        dev.sizeBytes = static_cast<uint64_t>(size & 0x7FFF) * 1024ull;
    } else {
        dev.installed = true;
        dev.sizeBytes = static_cast<uint64_t>(size) * 1024ull * 1024ull;
    }

    dev.locator = GetString(strings, stringsEnd, locatorIdx);
    dev.bank = GetString(strings, stringsEnd, bankIdx);
    dev.manufacturer = GetString(strings, stringsEnd, mfgIdx);
    dev.serial = GetString(strings, stringsEnd, serialIdx);
    dev.assetTag = GetString(strings, stringsEnd, assetIdx);
    dev.partNumber = GetString(strings, stringsEnd, partIdx);
}

}  // namespace

SmbiosInfo ParseSmbiosStructures(const uint8_t* data, size_t size) {
    SmbiosInfo info;
    if (data == nullptr || size < 4) {
        return info;
    }
    const uint8_t* p = data;
    const uint8_t* end = data + size;
    while (p + 4 <= end) {
        const uint8_t type = p[0];
        const uint8_t length = p[1];
        if (length < 4 || p + length > end) {
            break;
        }
        const uint16_t handle = ReadU16(p + 2);
        const uint8_t* strings = p + length;
        const uint8_t* next = NextStructure(strings, end);
        if (type == 127) {
            break;
        }
        if (type == 16) {
            MemoryArrayInfo array;
            ParseArray(p, length, handle, array);
            info.arrays.push_back(array);
        } else if (type == 17 && length >= 0x0E) {
            MemoryDeviceInfo dev;
            ParseDevice(p, length, handle, strings, next, dev);
            info.devices.push_back(dev);
        }
        if (next <= p) {
            break;
        }
        p = next;
    }
    return info;
}

SmbiosInfo ParseFirmwareTable(const uint8_t* data, size_t size) {
    SmbiosInfo info;
    if (data == nullptr || size < 8) {
        return info;
    }
    info.major = data[1];
    info.minor = data[2];
    info.dmiRevision = data[3];
    const uint32_t length = ReadU32(data + 4);
    const uint8_t* table = data + 8;
    size_t available = size - 8;
    size_t use = length;
    if (use > available) {
        use = available;
    }
    SmbiosInfo parsed = ParseSmbiosStructures(table, use);
    parsed.major = info.major;
    parsed.minor = info.minor;
    parsed.dmiRevision = info.dmiRevision;
    return parsed;
}

const char* MemoryTypeName(uint8_t type) {
    switch (type) {
        case 0x01: return "Other";
        case 0x02: return "Unknown";
        case 0x03: return "DRAM";
        case 0x07: return "RAM";
        case 0x09: return "Flash";
        case 0x0F: return "SDRAM";
        case 0x12: return "DDR";
        case 0x13: return "DDR2";
        case 0x14: return "DDR2 FB-DIMM";
        case 0x18: return "DDR3";
        case 0x19: return "FBD2";
        case 0x1A: return "DDR4";
        case 0x1B: return "LPDDR";
        case 0x1C: return "LPDDR2";
        case 0x1D: return "LPDDR3";
        case 0x1E: return "LPDDR4";
        case 0x1F: return "Logical NVDIMM";
        case 0x20: return "HBM";
        case 0x21: return "HBM2";
        case 0x22: return "DDR5";
        case 0x23: return "LPDDR5";
        case 0x24: return "HBM3";
        default: return "";
    }
}

const char* FormFactorName(uint8_t formFactor) {
    switch (formFactor) {
        case 0x01: return "Other";
        case 0x02: return "Unknown";
        case 0x03: return "SIMM";
        case 0x04: return "SIP";
        case 0x05: return "Chip";
        case 0x06: return "DIP";
        case 0x07: return "ZIP";
        case 0x08: return "Proprietary Card";
        case 0x09: return "DIMM";
        case 0x0A: return "TSOP";
        case 0x0B: return "Row of chips";
        case 0x0C: return "RIMM";
        case 0x0D: return "SODIMM";
        case 0x0E: return "SRIMM";
        case 0x0F: return "FB-DIMM";
        case 0x10: return "Die";
        default: return "";
    }
}

const char* ModuleKindName(uint16_t typeDetail) {
    if ((typeDetail & (1u << 15)) != 0) {
        return "LRDIMM";
    }
    if ((typeDetail & (1u << 13)) != 0) {
        return "RDIMM";
    }
    if ((typeDetail & (1u << 14)) != 0) {
        return "UDIMM";
    }
    return "";
}

const char* MemoryTechnologyName(uint8_t technology) {
    switch (technology) {
        case 0x04: return "NVDIMM-N";
        case 0x05: return "NVDIMM-F";
        case 0x06: return "NVDIMM-P";
        case 0x07: return "Intel Optane";
        default: return "";
    }
}

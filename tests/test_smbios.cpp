#include "present.h"
#include "smbios.h"

#include <cstdint>
#include <iostream>
#include <string>
#include <vector>

namespace {

int g_fails = 0;

void Expect(bool cond, const std::string& message) {
    if (!cond) {
        std::cerr << "FAIL " << message << "\n";
        ++g_fails;
    }
}

void PutU16(std::vector<uint8_t>& body, int offset, uint16_t value) {
    const int index = offset - 4;
    body[static_cast<size_t>(index)] = static_cast<uint8_t>(value & 0xFF);
    body[static_cast<size_t>(index + 1)] = static_cast<uint8_t>((value >> 8) & 0xFF);
}

void PutU32(std::vector<uint8_t>& body, int offset, uint32_t value) {
    const int index = offset - 4;
    body[static_cast<size_t>(index)] = static_cast<uint8_t>(value & 0xFF);
    body[static_cast<size_t>(index + 1)] = static_cast<uint8_t>((value >> 8) & 0xFF);
    body[static_cast<size_t>(index + 2)] = static_cast<uint8_t>((value >> 16) & 0xFF);
    body[static_cast<size_t>(index + 3)] = static_cast<uint8_t>((value >> 24) & 0xFF);
}

void PutU64(std::vector<uint8_t>& body, int offset, uint64_t value) {
    PutU32(body, offset, static_cast<uint32_t>(value & 0xFFFFFFFFu));
    PutU32(body, offset + 4, static_cast<uint32_t>((value >> 32) & 0xFFFFFFFFu));
}

class Table {
public:
    void Add(uint8_t type, uint16_t handle, const std::vector<uint8_t>& body,
             const std::vector<std::string>& strings) {
        std::vector<uint8_t> record;
        record.push_back(type);
        record.push_back(static_cast<uint8_t>(4 + body.size()));
        record.push_back(static_cast<uint8_t>(handle & 0xFF));
        record.push_back(static_cast<uint8_t>((handle >> 8) & 0xFF));
        record.insert(record.end(), body.begin(), body.end());
        for (const std::string& text : strings) {
            record.insert(record.end(), text.begin(), text.end());
            record.push_back(0);
        }
        record.push_back(0);
        if (strings.empty()) {
            record.push_back(0);
        }
        bytes.insert(bytes.end(), record.begin(), record.end());
    }

    std::vector<uint8_t> bytes;
};

std::vector<uint8_t> Wrap(const std::vector<uint8_t>& table, int major, int minor) {
    std::vector<uint8_t> out(8 + table.size());
    out[1] = static_cast<uint8_t>(major);
    out[2] = static_cast<uint8_t>(minor);
    const uint32_t length = static_cast<uint32_t>(table.size());
    out[4] = static_cast<uint8_t>(length & 0xFF);
    out[5] = static_cast<uint8_t>((length >> 8) & 0xFF);
    out[6] = static_cast<uint8_t>((length >> 16) & 0xFF);
    out[7] = static_cast<uint8_t>((length >> 24) & 0xFF);
    for (size_t i = 0; i < table.size(); ++i) {
        out[8 + i] = table[i];
    }
    return out;
}

}  // namespace

int main() {
    Expect(FormatBytes(0) == "0 B", "zero bytes");
    Expect(FormatBytes(16ull << 30) == "16 GB", "16 GB");
    Expect(FormatBytes(8ull << 30) == "8 GB", "8 GB");
    Expect(FormatBytes(1536ull << 20) == "1.5 GB", "1.5 GB");
    Expect(FormatBytes(512ull << 20) == "512 MB", "512 MB");
    Expect(FormatBytes(2048ull * 1024ull) == "2 MB", "2 MB");
    Expect(std::string(kAuthor) == "charles wei with AI", "author");
    Expect(std::string(kAboutDate) == "2026-12-08", "date");
    Expect(std::string(MemoryTypeName(0x22)) == "DDR5", "ddr5 name");
    Expect(std::string(FormFactorName(0x0D)) == "SODIMM", "sodimm name");
    Expect(std::string(ModuleKindName(1u << 14)) == "UDIMM", "udimm");
    Expect(std::string(ModuleKindName(1u << 15)) == "LRDIMM", "lrdimm wins");

    Table table;
    std::vector<uint8_t> arrayBody(0x17 - 4, 0);
    arrayBody[0] = 0x03;
    arrayBody[1] = 0x03;
    arrayBody[2] = 0x06;
    PutU32(arrayBody, 0x07, 0x80000000u);
    PutU16(arrayBody, 0x0D, 2);
    PutU64(arrayBody, 0x0F, 128ull << 30);
    table.Add(16, 0x1000, arrayBody, {});

    std::vector<uint8_t> installed(0x5C - 4, 0);
    PutU16(installed, 0x04, 0x1000);
    PutU16(installed, 0x08, 64);
    PutU16(installed, 0x0A, 64);
    PutU16(installed, 0x0C, 16384);
    installed[0x0E - 4] = 0x0D;
    installed[0x10 - 4] = 1;
    installed[0x11 - 4] = 2;
    installed[0x12 - 4] = 0x22;
    PutU16(installed, 0x13, static_cast<uint16_t>(1u << 14));
    PutU16(installed, 0x15, 6400);
    installed[0x17 - 4] = 3;
    installed[0x18 - 4] = 4;
    installed[0x19 - 4] = 5;
    installed[0x1A - 4] = 6;
    installed[0x1B - 4] = 2;
    PutU16(installed, 0x20, 5600);
    PutU16(installed, 0x26, 1100);
    table.Add(17, 0x0011, installed,
              {"DIMM_A1", "BANK 0", "Samsung  ", "S123", "Asset1", "M5-5600"});

    std::vector<uint8_t> empty(0x1B - 4, 0);
    PutU16(empty, 0x04, 0x1000);
    empty[0x10 - 4] = 1;
    empty[0x11 - 4] = 2;
    empty[0x17 - 4] = 3;
    table.Add(17, 0x0012, empty, {"DIMM_B1", "BANK 1", "NO DIMM"});

    std::vector<uint8_t> end(0, 0);
    table.Add(127, 0x007F, end, {});
    table.bytes.push_back(17);
    table.bytes.push_back(0x1B);
    table.bytes.push_back(0x99);
    table.bytes.push_back(0x00);

    const std::vector<uint8_t> wrapped = Wrap(table.bytes, 3, 6);
    const SmbiosInfo info = ParseFirmwareTable(wrapped.data(), wrapped.size());
    Expect(info.major == 3 && info.minor == 6, "smbios version");
    Expect(info.arrays.size() == 1, "one array");
    Expect(info.arrays[0].maxCapacityBytes == (128ull << 30), "array capacity");
    Expect(info.arrays[0].deviceCount == 2, "array device count");
    Expect(info.devices.size() == 2, "garbage after end-of-table ignored");

    const std::vector<SlotView> slots = BuildSlots(info);
    Expect(slots.size() == 2, "two views");
    Expect(slots[0].installed, "first installed");
    Expect(slots[0].cells[0] == "DIMM_A1", "locator trimmed");
    Expect(slots[0].cells[1] == "Samsung", "brand trimmed");
    Expect(slots[0].cells[2] == "16 GB", "capacity");
    Expect(slots[0].cells[3] == "DDR5", "type");
    Expect(slots[0].cells[4] == "5600 MT/s", "configured speed");
    Expect(slots[0].cells[5] == "SODIMM", "form");
    Expect(slots[0].cells[6] == "M5-5600", "part");
    Expect(slots[0].cells[7] == "S123", "serial");
    Expect(slots[0].detail.find("状态: 已安装") != std::string::npos, "detail installed");
    Expect(slots[0].detail.find("标称速率: 6400 MT/s") != std::string::npos, "rated speed");
    Expect(slots[0].detail.find("模块: UDIMM") != std::string::npos, "module kind");
    Expect(slots[0].detail.find("配置电压: 1.10 V") != std::string::npos, "voltage");
    Expect(slots[0].detail.find("秩: 2") != std::string::npos, "rank");
    Expect(slots[0].detail.find("阵列位置: 主板") != std::string::npos, "board");
    Expect(slots[0].detail.find("纠错: 多比特 ECC") != std::string::npos, "ecc");

    Expect(!slots[1].installed, "second empty");
    Expect(slots[1].cells[0] == "DIMM_B1", "empty slot keeps locator");
    for (int col = 1; col < 8; ++col) {
        Expect(slots[1].cells[col] == "未安装", std::string("empty column ") + std::to_string(col));
    }
    Expect(slots[1].detail.find("状态: 未安装") != std::string::npos, "detail empty");
    Expect(slots[1].detail.find("品牌: 未安装") != std::string::npos, "detail brand empty");

    Table sizes;
    std::vector<uint8_t> kb(0x17 - 4, 0);
    PutU16(kb, 0x0C, static_cast<uint16_t>(0x8000 | 2048));
    kb[0x10 - 4] = 1;
    kb[0x12 - 4] = 0x18;
    PutU16(kb, 0x15, 1600);
    sizes.Add(17, 1, kb, {"A"});

    std::vector<uint8_t> ext(0x20 - 4, 0);
    PutU16(ext, 0x0C, 0x7FFF);
    ext[0x10 - 4] = 1;
    PutU32(ext, 0x1C, 32768);
    sizes.Add(17, 2, ext, {"B"});

    std::vector<uint8_t> fast(0x5C - 4, 0);
    PutU16(fast, 0x0C, 1024);
    fast[0x10 - 4] = 1;
    PutU16(fast, 0x15, 0xFFFF);
    PutU16(fast, 0x20, 0xFFFF);
    PutU32(fast, 0x54, 7200);
    PutU32(fast, 0x58, 6400);
    sizes.Add(17, 3, fast, {"C"});

    std::vector<uint8_t> unknownBrand(0x17 - 4, 0);
    PutU16(unknownBrand, 0x0C, 4096);
    unknownBrand[0x10 - 4] = 1;
    unknownBrand[0x12 - 4] = 0x18;
    PutU16(unknownBrand, 0x15, 1600);
    sizes.Add(17, 4, unknownBrand, {"D"});

    const SmbiosInfo sized = ParseSmbiosStructures(sizes.bytes.data(), sizes.bytes.size());
    const std::vector<SlotView> sizeViews = BuildSlots(sized);
    Expect(sizeViews.size() == 4, "size cases");
    Expect(sizeViews[0].cells[2] == "2 MB", "kilobyte size");
    Expect(sizeViews[0].cells[3] == "DDR3", "ddr3");
    Expect(sizeViews[1].cells[2] == "32 GB", "extended size");
    Expect(sizeViews[2].cells[4] == "6400 MT/s", "extended configured speed");
    Expect(sizeViews[2].detail.find("标称速率: 7200 MT/s") != std::string::npos, "extended rated speed");
    Expect(sizeViews[3].cells[1] == "未知", "missing brand");

    Expect(ParseSmbiosStructures(nullptr, 0).devices.empty(), "null table");
    const uint8_t tiny[] = {17, 3, 0, 0};
    Expect(ParseSmbiosStructures(tiny, sizeof(tiny)).devices.empty(), "truncated structure");

    ExportInput exp;
    exp.totalPhys = 16ull << 30;
    exp.availPhys = 6ull << 30;
    exp.loadPercent = 62;
    exp.commitLimit = 20ull << 30;
    exp.when = "2026-12-08 15:04:05";
    const std::string text = BuildExportText(exp, info);
    Expect(text.find("charles wei with AI") != std::string::npos, "export author");
    Expect(text.find("2026-12-08") != std::string::npos, "export date");
    Expect(text.find("2026-12-08 15:04:05") != std::string::npos, "export timestamp");
    Expect(text.find("未安装") != std::string::npos, "export empty slot");
    Expect(text.find("Samsung") != std::string::npos, "export brand");
    Expect(text.find("物理内存总量: 16 GB") != std::string::npos, "export total");
    Expect(text.find("meminfo-") == std::string::npos, "export body is not the filename");

    SummaryInput summary;
    summary.moduleBytes = 16ull << 30;
    summary.slots = 2;
    summary.installed = 1;
    summary.empty = 1;
    const std::string line = BuildSummary(summary);
    Expect(line.find("空槽 1") != std::string::npos, "summary empty count");
    Expect(line.find("插槽 1/2") != std::string::npos, "summary slots");

    if (g_fails != 0) {
        std::cerr << g_fails << " failed\n";
        return 1;
    }
    std::cout << "all tests passed\n";
    return 0;
}

#pragma once

#include "smbios.h"

#include <cstdint>
#include <string>
#include <vector>

inline constexpr const char* kAuthor = "charles wei with AI";
inline constexpr const char* kAboutDate = "2026-12-08";

inline constexpr const char* kColumns[8] = {
    "位置", "品牌", "容量", "类型", "速率", "外形", "部件号", "序列号",
};

struct SlotView {
    bool installed = false;
    std::string cells[8];
    std::string detail;
};

struct SummaryInput {
    uint64_t moduleBytes = 0;
    int slots = 0;
    int installed = 0;
    int empty = 0;
    bool hasFirmwareInstalled = false;
    uint64_t firmwareInstalledBytes = 0;
    uint64_t commitLimit = 0;
    uint64_t maxCapacity = 0;
};

struct ExportInput {
    uint64_t totalPhys = 0;
    uint64_t availPhys = 0;
    uint32_t loadPercent = 0;
    uint64_t commitLimit = 0;
    uint64_t commitAvail = 0;
    uint64_t virtualTotal = 0;
    uint64_t virtualAvail = 0;
    bool hasFirmwareInstalled = false;
    uint64_t firmwareInstalledBytes = 0;
    std::string when;
    std::string warning;
};

std::string FormatBytes(uint64_t bytes);
std::string BuildSummary(const SummaryInput& input);
std::vector<SlotView> BuildSlots(const SmbiosInfo& info);
std::string BuildExportText(const ExportInput& input, const SmbiosInfo& info);

#pragma once

#include <cstddef>
#include <cstdint>
#include <string>
#include <vector>

// SMBIOS Type 16, Physical Memory Array.
struct MemoryArrayInfo {
    uint16_t handle = 0;
    uint8_t location = 0;
    uint8_t use = 0;
    uint8_t errorCorrection = 0;
    uint64_t maxCapacityBytes = 0;
    uint16_t deviceCount = 0;
};

// SMBIOS Type 17, Memory Device. installed is false when Size is 0.
struct MemoryDeviceInfo {
    bool installed = false;
    bool sizeUnknown = false;
    uint16_t handle = 0;
    uint16_t arrayHandle = 0;
    uint16_t totalWidth = 0;
    uint16_t dataWidth = 0;
    uint64_t sizeBytes = 0;
    uint8_t formFactor = 0;
    uint8_t memoryType = 0;
    uint16_t typeDetail = 0;
    uint32_t speedMt = 0;
    uint32_t configuredSpeedMt = 0;
    uint16_t minVoltageMv = 0;
    uint16_t maxVoltageMv = 0;
    uint16_t configuredVoltageMv = 0;
    uint8_t rank = 0;
    uint8_t technology = 0;
    std::string locator;
    std::string bank;
    std::string manufacturer;
    std::string serial;
    std::string assetTag;
    std::string partNumber;
};

struct SmbiosInfo {
    int major = 0;
    int minor = 0;
    int dmiRevision = 0;
    std::vector<MemoryArrayInfo> arrays;
    std::vector<MemoryDeviceInfo> devices;
};

// Parse a raw SMBIOS structure stream (no 8-byte firmware header).
SmbiosInfo ParseSmbiosStructures(const uint8_t* data, size_t size);

// Parse the buffer returned by GetSystemFirmwareTable('RSMB').
SmbiosInfo ParseFirmwareTable(const uint8_t* data, size_t size);

const char* MemoryTypeName(uint8_t type);
const char* FormFactorName(uint8_t formFactor);
const char* ModuleKindName(uint16_t typeDetail);
const char* MemoryTechnologyName(uint8_t technology);

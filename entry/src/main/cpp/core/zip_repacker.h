#pragma once
#include "common.h"
#include <memory>
namespace dock {
struct ZipEntry {
    std::string name;
    uint16_t flags = 0, method = 0, time = 0, date = 0;
    uint32_t crc = 0, compressedSize = 0, size = 0, localOffset = 0, externalAttributes = 0;
    uint64_t dataOffset = 0;
    int64_t libraryPosition = 0;
    Bytes comment;
    bool directory() const { return !name.empty() && name.back() == '/'; }
};
struct ZipLayout { uint64_t cdOffset = 0, cdSize = 0, eocdOffset = 0; Bytes eocd; };
ZipLayout readZipLayout(const ReadFile& file);
class ZipArchive {
    std::string path_;
    ReadFile file_;
    void* stream_ = nullptr;
    void* zip_ = nullptr;
    std::vector<ZipEntry> entries_;
    ZipLayout layout_;
    std::map<std::string, size_t> names_;
public:
    explicit ZipArchive(const std::string& path);
    ~ZipArchive();
    ZipArchive(const ZipArchive&) = delete;
    ZipArchive& operator=(const ZipArchive&) = delete;
    const ZipLayout& layout() const { return layout_; }
    const ReadFile& file() const { return file_; }
    const std::vector<ZipEntry>& entries() const { return entries_; }
    const ZipEntry* find(const std::string& name) const;
    Bytes read(const ZipEntry& entry, size_t maximum);
    void stream(const ZipEntry& entry, const std::function<void(const uint8_t*, size_t)>& consume);
    TrackedEntries precheck();
    TrackedEntries trackedDigests();
    std::vector<std::string> dexNames() const;
};
bool oldSignature(const std::string& name);
bool isNativeLib(const ZipEntry& entry);
bool tracked(const ZipEntry& entry);
uint32_t requiredAlignment(const ZipEntry& entry, bool extractNativeLibs);
void verifyTracked(ZipArchive& archive, const TrackedEntries& expected, bool extractNativeLibs = true);
using DexReplacements = std::map<std::string, std::string>;
void repackZip(ZipArchive& source, const DexReplacements& dexes, const std::string& output, const std::string& workDir, bool extractNativeLibs = true);
}

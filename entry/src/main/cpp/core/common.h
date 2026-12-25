#pragma once
#include <cstdint>
#include <filesystem>
#include <functional>
#include <map>
#include <stdexcept>
#include <string>
#include <vector>
#include <mbedtls/sha256.h>

namespace dock {
using Bytes = std::vector<uint8_t>;
constexpr size_t kChunk = 1024 * 1024;
struct Error : std::runtime_error {
    std::string stage;
    int code;
    Error(std::string stage, int code, const std::string& message);
};
void require(bool condition, const std::string& stage, const std::string& message, int code = 10001);
uint16_t u16(const Bytes& bytes, size_t offset);
uint32_t u32(const Bytes& bytes, size_t offset);
uint64_t u64(const Bytes& bytes, size_t offset);
void put16(Bytes& bytes, uint16_t value);
void put32(Bytes& bytes, uint32_t value);
void put64(Bytes& bytes, uint64_t value);
void set32(Bytes& bytes, size_t offset, uint32_t value);
void append(Bytes& bytes, const Bytes& more);
Bytes lp(const Bytes& bytes);
Bytes slice(const Bytes& bytes, size_t offset, size_t count);
std::string hex(const Bytes& bytes);
class Sha256 {
    mbedtls_sha256_context context_;
public:
    Sha256();
    ~Sha256();
    Sha256(const Sha256&) = delete;
    Sha256& operator=(const Sha256&) = delete;
    void update(const uint8_t* data, size_t size);
    Bytes finish();
};
Bytes sha256(const Bytes& data);
class ReadFile {
    int fd_ = -1;
    uint64_t size_ = 0;
public:
    explicit ReadFile(const std::string& path);
    ~ReadFile();
    ReadFile(const ReadFile&) = delete;
    ReadFile& operator=(const ReadFile&) = delete;
    uint64_t size() const { return size_; }
    void read(uint64_t offset, uint8_t* data, size_t count) const;
    Bytes read(uint64_t offset, size_t count) const;
};
class WriteFile {
    int fd_ = -1;
    uint64_t position_ = 0;
    Bytes buffer_;
    size_t buffered_ = 0;
    void writeAll(const uint8_t* data, size_t count);
public:
    explicit WriteFile(const std::string& path);
    ~WriteFile();
    WriteFile(const WriteFile&) = delete;
    WriteFile& operator=(const WriteFile&) = delete;
    void write(const uint8_t* data, size_t count);
    void write(const Bytes& data) { write(data.data(), data.size()); }
    uint64_t position() const { return position_; }
    void flush();
    void sync();
};
Bytes readFile(const std::string& path, size_t maximum);
void atomicWrite(const std::string& path, const Bytes& data);
void syncDirectory(const std::filesystem::path& path);
void copyRange(const ReadFile& source, uint64_t offset, uint64_t count, WriteFile& target, Bytes& scratch);
void copyRange(const ReadFile& source, uint64_t offset, uint64_t count, WriteFile& target);
std::string fileSha256(const std::string& path);
struct EntryDigest { uint64_t size; std::string sha256; };
using TrackedEntries = std::map<std::string, EntryDigest>;
}

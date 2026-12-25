#include "common.h"
#include <algorithm>
#include <cerrno>
#include <cstring>
#include <fcntl.h>
#include <sys/stat.h>
#include <unistd.h>

namespace dock {
Error::Error(std::string s, int c, const std::string& m)
    : std::runtime_error(s + ": " + m), stage(std::move(s)), code(c) {}
void require(bool c, const std::string& s, const std::string& m, int code) {
    if (!c) throw Error(s, code, m);
}
uint16_t u16(const Bytes& b, size_t o) {
    require(o <= b.size() && b.size() - o >= 2, "VERIFY", "truncated uint16");
    return static_cast<uint16_t>(b[o] | (b[o + 1] << 8));
}
uint32_t u32(const Bytes& b, size_t o) {
    require(o <= b.size() && b.size() - o >= 4, "VERIFY", "truncated uint32");
    return uint32_t(b[o]) | (uint32_t(b[o + 1]) << 8) | (uint32_t(b[o + 2]) << 16) | (uint32_t(b[o + 3]) << 24);
}
uint64_t u64(const Bytes& b, size_t o) { return u32(b, o) | (uint64_t(u32(b, o + 4)) << 32); }
void put16(Bytes& b, uint16_t v) { b.push_back(v & 255); b.push_back(v >> 8); }
void put32(Bytes& b, uint32_t v) { for (int i = 0; i < 4; ++i) b.push_back((v >> (i * 8)) & 255); }
void put64(Bytes& b, uint64_t v) { for (int i = 0; i < 8; ++i) b.push_back((v >> (i * 8)) & 255); }
void set32(Bytes& b, size_t o, uint32_t v) {
    require(o <= b.size() && b.size() - o >= 4, "VERIFY", "invalid uint32 write");
    for (int i = 0; i < 4; ++i) b[o + i] = (v >> (i * 8)) & 255;
}
void append(Bytes& b, const Bytes& m) { b.insert(b.end(), m.begin(), m.end()); }
Bytes lp(const Bytes& b) { require(b.size() <= UINT32_MAX, "SIGN_V2", "oversized length-prefixed data"); Bytes r; put32(r, b.size()); append(r, b); return r; }
Bytes slice(const Bytes& b, size_t o, size_t n) {
    require(o <= b.size() && n <= b.size() - o, "VERIFY", "truncated binary field");
    return Bytes(b.begin() + o, b.begin() + o + n);
}
std::string hex(const Bytes& b) {
    constexpr char chars[] = "0123456789abcdef";
    std::string s; s.reserve(b.size() * 2);
    for (uint8_t c : b) { s.push_back(chars[c >> 4]); s.push_back(chars[c & 15]); }
    return s;
}
Sha256::Sha256() { mbedtls_sha256_init(&context_); require(mbedtls_sha256_starts(&context_, 0) == 0, "VERIFY", "SHA-256 init failed"); }
Sha256::~Sha256() { mbedtls_sha256_free(&context_); }
void Sha256::update(const uint8_t* d, size_t n) { require(mbedtls_sha256_update(&context_, d, n) == 0, "VERIFY", "SHA-256 update failed"); }
Bytes Sha256::finish() { Bytes b(32); require(mbedtls_sha256_finish(&context_, b.data()) == 0, "VERIFY", "SHA-256 finish failed"); return b; }
Bytes sha256(const Bytes& b) { Sha256 h; h.update(b.data(), b.size()); return h.finish(); }
ReadFile::ReadFile(const std::string& path) {
    fd_ = ::open(path.c_str(), O_RDONLY | O_CLOEXEC | O_NOFOLLOW);
    require(fd_ >= 0, "INPUT", "cannot open regular input file");
    struct stat s{};
    if (::fstat(fd_, &s) != 0 || !S_ISREG(s.st_mode) || s.st_size < 0) {
        ::close(fd_); fd_ = -1; throw Error("INPUT", 10002, "input must be a regular file");
    }
    size_ = static_cast<uint64_t>(s.st_size);
}
ReadFile::~ReadFile() { if (fd_ >= 0) ::close(fd_); }
void ReadFile::read(uint64_t o, uint8_t* d, size_t n) const {
    require(o <= size_ && n <= size_ - o, "INPUT", "truncated file range");
    size_t done = 0;
    while (done < n) {
        ssize_t got = ::pread(fd_, d + done, n - done, static_cast<off_t>(o + done));
        if (got < 0 && errno == EINTR) continue;
        require(got > 0, "INPUT", "short or failed file read"); done += static_cast<size_t>(got);
    }
}
Bytes ReadFile::read(uint64_t o, size_t n) const { Bytes b(n); read(o, b.data(), n); return b; }
WriteFile::WriteFile(const std::string& path) {
    fd_ = ::open(path.c_str(), O_WRONLY | O_CREAT | O_EXCL | O_CLOEXEC | O_NOFOLLOW, 0600);
    require(fd_ >= 0, "ZIP_ALIGN", "cannot create exclusive output file");
}
WriteFile::~WriteFile() {
    if (fd_ >= 0) {
        if (buffered_ > 0) {
            size_t done = 0;
            while (done < buffered_) {
                ssize_t wrote = ::write(fd_, buffer_.data() + done, buffered_ - done);
                if (wrote < 0 && errno == EINTR) continue;
                if (wrote <= 0) break;
                done += static_cast<size_t>(wrote);
            }
        }
        ::close(fd_);
    }
}
void WriteFile::writeAll(const uint8_t* d, size_t n) {
    size_t done = 0;
    while (done < n) {
        ssize_t wrote = ::write(fd_, d + done, n - done);
        if (wrote < 0 && errno == EINTR) continue;
        require(wrote > 0, "ZIP_ALIGN", "short or failed output write");
        done += static_cast<size_t>(wrote);
    }
}
void WriteFile::flush() {
    if (buffered_ == 0) return;
    writeAll(buffer_.data(), buffered_);
    buffered_ = 0;
}
void WriteFile::write(const uint8_t* d, size_t n) {
    if (n == 0) return;
    if (buffer_.empty()) {
        if (n >= kChunk) {
            writeAll(d, n);
            position_ += n;
            return;
        }
        buffer_.resize(kChunk);
    }
    if (buffered_ + n <= buffer_.size()) {
        std::memcpy(buffer_.data() + buffered_, d, n);
        buffered_ += n;
        position_ += n;
        return;
    }
    size_t offset = 0;
    if (buffered_ > 0) {
        size_t space = buffer_.size() - buffered_;
        std::memcpy(buffer_.data() + buffered_, d, space);
        buffered_ = buffer_.size();
        flush();
        offset += space;
        n -= space;
        position_ += space;
    }
    if (n >= buffer_.size()) {
        writeAll(d + offset, n);
        position_ += n;
    } else if (n > 0) {
        std::memcpy(buffer_.data(), d + offset, n);
        buffered_ = n;
        position_ += n;
    }
}
void WriteFile::sync() {
    flush();
    require(::fsync(fd_) == 0, "ZIP_ALIGN", "output fsync failed");
}
Bytes readFile(const std::string& path, size_t max) { ReadFile f(path); require(f.size() <= max, "INPUT", "file exceeds safety budget"); return f.read(0, f.size()); }
void syncDirectory(const std::filesystem::path& path) {
    int fd = ::open(path.c_str(), O_RDONLY | O_DIRECTORY | O_CLOEXEC);
    require(fd >= 0, "ZIP_ALIGN", "cannot open output directory");
    int result = ::fsync(fd); ::close(fd);
    require(result == 0, "ZIP_ALIGN", "directory fsync failed");
}
void atomicWrite(const std::string& path, const Bytes& b) {
    std::filesystem::path p(path);
    std::filesystem::create_directories(p.parent_path());
    const std::string tmp = path + ".new-" + std::to_string(::getpid());
    require(!std::filesystem::exists(path), "HUKS_KEY", "persistent identity already exists");
    try {
        { WriteFile f(tmp); f.write(b); f.sync(); }
        require(::rename(tmp.c_str(), path.c_str()) == 0, "HUKS_KEY", "identity atomic rename failed");
        syncDirectory(p.parent_path());
    } catch (...) { ::unlink(tmp.c_str()); throw; }
}
void copyRange(const ReadFile& source, uint64_t o, uint64_t n, WriteFile& target, Bytes& scratch) {
    if (n == 0) return;
    if (scratch.empty()) scratch.resize(kChunk);
    while (n != 0) {
        size_t count = std::min<uint64_t>(n, scratch.size());
        source.read(o, scratch.data(), count);
        target.write(scratch.data(), count);
        o += count;
        n -= count;
    }
}
void copyRange(const ReadFile& source, uint64_t o, uint64_t n, WriteFile& target) {
    if (n == 0) return;
    Bytes scratch(std::min<uint64_t>(n, kChunk));
    copyRange(source, o, n, target, scratch);
}
std::string fileSha256(const std::string& path) {
    ReadFile f(path); Sha256 h; Bytes b(kChunk);
    for (uint64_t o = 0; o < f.size();) { size_t n = std::min<uint64_t>(b.size(), f.size() - o); f.read(o, b.data(), n); h.update(b.data(), n); o += n; }
    return hex(h.finish());
}
}

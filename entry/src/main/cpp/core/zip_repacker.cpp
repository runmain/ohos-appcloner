#include "zip_repacker.h"
#include <algorithm>
#include <cctype>
#include <cstring>
#include <regex>
#include <set>
#include <zlib.h>

namespace dock {
namespace {
constexpr size_t kStreamBuf = 256 * 1024;
}
ZipLayout readZipLayout(const ReadFile& file) {
    require(file.size() >= 22 && file.size() < UINT32_MAX, "INPUT", "ZIP32 APK must be complete and less than 4 GiB");
    size_t tailSize = std::min<uint64_t>(file.size(), 65557); uint64_t start = file.size() - tailSize; Bytes tail = file.read(start, tailSize);
    for (size_t p = tail.size() - 22;; --p) {
        if (u32(tail, p) == 0x06054b50 && p + 22 + u16(tail, p + 20) == tail.size()) {
            require(u16(tail, p + 4) == 0 && u16(tail, p + 6) == 0 && u16(tail, p + 8) == u16(tail, p + 10) && u16(tail, p + 10) != 0xffff, "INPUT", "split/multidisk/ZIP64 archive is not supported");
            ZipLayout l; l.cdSize = u32(tail, p + 12); l.cdOffset = u32(tail, p + 16); l.eocdOffset = start + p; l.eocd = slice(tail, p, tail.size() - p);
            require(l.cdOffset != UINT32_MAX && l.cdSize != UINT32_MAX && l.cdOffset + l.cdSize == l.eocdOffset, "INPUT", "central directory is corrupt or ZIP64");
            require(l.eocdOffset < 20 || u32(file.read(l.eocdOffset - 20, 4), 0) != 0x07064b50, "INPUT", "ZIP64 locator is unsupported");
            return l;
        }
        if (p == 0) break;
    }
    throw Error("INPUT", 10003, "ZIP EOCD missing, truncated or trailing data");
}
ZipArchive::ZipArchive(const std::string& path) : path_(path), file_(path), layout_(readZipLayout(file_)) {
    uint32_t count = u16(layout_.eocd, 10);
    require(count > 0 && layout_.cdSize <= 64 * kChunk, "INPUT", "invalid central directory budget");
    Bytes cd = file_.read(layout_.cdOffset, layout_.cdSize);
    entries_.reserve(count);
    std::vector<std::pair<uint64_t, uint64_t>> ranges;
    ranges.reserve(count);
    Bytes localBuf;
    localBuf.reserve(512);
    size_t pos = 0;
    for (uint32_t i = 0; i < count; ++i) {
        require(pos + 46 <= cd.size(), "INPUT", "truncated central directory");
        require(u32(cd, pos) == 0x02014b50 && u16(cd, pos + 34) == 0, "INPUT", "invalid or split ZIP entry");
        uint16_t nameSize = u16(cd, pos + 28), extraSize = u16(cd, pos + 30), commentSize = u16(cd, pos + 32);
        require(nameSize > 0 && pos + 46 + nameSize + extraSize + commentSize <= cd.size(), "INPUT", "invalid entry name/extra/comment bounds");
        ZipEntry e;
        e.name.assign(reinterpret_cast<const char*>(cd.data() + pos + 46), nameSize);
        require(e.name.find('\0') == std::string::npos && e.name.front() != '/' && e.name.find('\\') == std::string::npos, "INPUT", "unsafe ZIP entry name");
        require(e.name != ".." && e.name.rfind("../", 0) != 0 && e.name.find("/../") == std::string::npos && (e.name.size() < 3 || e.name.substr(e.name.size() - 3) != "/.."), "INPUT", "ZIP path traversal rejected");
        require(names_.emplace(e.name, entries_.size()).second, "INPUT", "duplicate ZIP entry: " + e.name);
        e.flags = u16(cd, pos + 8); e.method = u16(cd, pos + 10); e.time = u16(cd, pos + 12); e.date = u16(cd, pos + 14);
        e.crc = u32(cd, pos + 16); e.compressedSize = u32(cd, pos + 20); e.size = u32(cd, pos + 24);
        e.externalAttributes = u32(cd, pos + 38); e.localOffset = u32(cd, pos + 42);
        require(!(e.flags & (1 | 0x40)) && (e.method == 0 || e.method == 8), "INPUT", "encrypted or unsupported compression entry: " + e.name);
        require(e.compressedSize != UINT32_MAX && e.size != UINT32_MAX && e.localOffset != UINT32_MAX && e.size <= 512 * kChunk, "INPUT", "ZIP64 or excessive entry size");
        require(e.method != 0 || e.compressedSize == e.size, "INPUT", "STORED size mismatch");
        require(e.localOffset + uint64_t(30) + nameSize <= layout_.cdOffset, "INPUT", "invalid local header offset");
        localBuf.resize(30 + nameSize);
        file_.read(e.localOffset, localBuf.data(), localBuf.size());
        require(u32(localBuf, 0) == 0x04034b50 && u16(localBuf, 6) == e.flags && u16(localBuf, 8) == e.method && u16(localBuf, 26) == nameSize, "INPUT", "local/central ZIP header mismatch");
        e.dataOffset = e.localOffset + uint64_t(30) + nameSize + u16(localBuf, 28);
        require(e.dataOffset + e.compressedSize <= layout_.cdOffset && std::memcmp(localBuf.data() + 30, e.name.data(), nameSize) == 0, "INPUT", "local name or data range mismatch");
        if (!(e.flags & 8)) require(u32(localBuf, 14) == e.crc && u32(localBuf, 18) == e.compressedSize && u32(localBuf, 22) == e.size, "INPUT", "local CRC/size differs from central directory");
        const size_t extraBase = pos + 46 + nameSize;
        const size_t extraEnd = extraBase + extraSize;
        for (size_t x = extraBase; x < extraEnd;) {
            require(extraEnd - x >= 4 && u16(cd, x + 2) <= extraEnd - x - 4 && u16(cd, x) != 1, "INPUT", "malformed/ZIP64 central extra field");
            x += 4 + u16(cd, x + 2);
        }
        if (commentSize > 0) e.comment.assign(cd.begin() + extraEnd, cd.begin() + extraEnd + commentSize);
        ranges.emplace_back(e.localOffset, e.dataOffset + e.compressedSize);
        entries_.push_back(std::move(e));
        pos = extraEnd + commentSize;
    }
    require(pos == cd.size(), "INPUT", "central directory count/size mismatch");
    std::sort(ranges.begin(), ranges.end());
    for (size_t i = 1; i < ranges.size(); ++i) require(ranges[i].first >= ranges[i - 1].second, "INPUT", "overlapping ZIP entry ranges");
}
ZipArchive::~ZipArchive() {
    if (inflate_) {
        auto* zs = static_cast<z_stream*>(inflate_);
        ::inflateEnd(zs);
        delete zs;
        inflate_ = nullptr;
    }
}
const ZipEntry* ZipArchive::find(const std::string& n) const { auto i = names_.find(n); return i == names_.end() ? nullptr : &entries_[i->second]; }
void ZipArchive::stream(const ZipEntry& e, const std::function<void(const uint8_t*, size_t)>& consume) {
    if (outBuf_.empty()) outBuf_.resize(kStreamBuf);
    uLong actualCrc = ::crc32(0L, Z_NULL, 0);
    uint64_t total = 0;
    if (e.method == 0) {
        uint64_t offset = e.dataOffset;
        uint64_t remaining = e.compressedSize;
        while (remaining > 0) {
            size_t n = std::min<uint64_t>(remaining, outBuf_.size());
            file_.read(offset, outBuf_.data(), n);
            offset += n;
            remaining -= n;
            total += n;
            actualCrc = ::crc32(actualCrc, outBuf_.data(), static_cast<uInt>(n));
            consume(outBuf_.data(), n);
        }
        require(total == e.size && static_cast<uint32_t>(actualCrc) == e.crc, "INPUT", "ZIP CRC/length mismatch: " + e.name);
        return;
    }
    require(e.compressedSize > 0, "INPUT", "corrupt compressed data: " + e.name);
    if (inBuf_.empty()) inBuf_.resize(kStreamBuf);
    z_stream* zs = static_cast<z_stream*>(inflate_);
    if (!zs) {
        auto* fresh = new z_stream{};
        if (::inflateInit2(fresh, -MAX_WBITS) != Z_OK) {
            delete fresh;
            throw Error("INPUT", 10001, "zlib inflate init failed");
        }
        inflate_ = fresh;
        zs = fresh;
    } else {
        require(::inflateReset(zs) == Z_OK, "INPUT", "zlib inflate reset failed");
    }
    zs->next_in = Z_NULL;
    zs->avail_in = 0;
    uint64_t offset = e.dataOffset;
    uint64_t remaining = e.compressedSize;
    int ret = Z_OK;
    while (ret != Z_STREAM_END) {
        if (zs->avail_in == 0) {
            require(remaining > 0, "INPUT", "corrupt compressed data: " + e.name);
            size_t chunk = std::min<uint64_t>(remaining, inBuf_.size());
            file_.read(offset, inBuf_.data(), chunk);
            offset += chunk;
            remaining -= chunk;
            zs->next_in = inBuf_.data();
            zs->avail_in = static_cast<uInt>(chunk);
        }
        zs->next_out = outBuf_.data();
        zs->avail_out = static_cast<uInt>(outBuf_.size());
        ret = ::inflate(zs, Z_NO_FLUSH);
        require(ret == Z_OK || ret == Z_STREAM_END, "INPUT", "corrupt compressed data: " + e.name);
        size_t produced = outBuf_.size() - zs->avail_out;
        if (produced > 0) {
            total += produced;
            require(total <= e.size, "INPUT", "ZIP expansion exceeds declared size");
            actualCrc = ::crc32(actualCrc, outBuf_.data(), static_cast<uInt>(produced));
            consume(outBuf_.data(), produced);
        }
    }
    require(total == e.size && static_cast<uint32_t>(actualCrc) == e.crc, "INPUT", "ZIP CRC/length mismatch: " + e.name);
}
Bytes ZipArchive::read(const ZipEntry& e, size_t max) { require(e.size <= max, "INPUT", "entry exceeds parser memory budget"); Bytes b; b.reserve(e.size); stream(e, [&](const uint8_t* p, size_t n) { b.insert(b.end(), p, p + n); }); return b; }
bool isNativeLib(const ZipEntry& e) {
    return !e.directory() && e.name.rfind("lib/", 0) == 0 && e.name.size() >= 3 && e.name.substr(e.name.size() - 3) == ".so";
}
bool tracked(const ZipEntry& e) {
    if (e.directory() || oldSignature(e.name) || e.name == kOriginalCertificateAsset) return false;
    static const std::regex dexPattern("^classes([2-9]|[1-9][0-9]+)?\\.dex$");
    return !std::regex_match(e.name, dexPattern);
}
std::string trackedEntriesSha256(const TrackedEntries& entries) {
    Sha256 digest;
    static constexpr char domain[] = "APK-DOCK-PROTECTED-ENTRIES-V1";
    digest.update(reinterpret_cast<const uint8_t*>(domain), sizeof(domain) - 1);
    for (const auto& item : entries) {
        Bytes record;
        require(item.first.size() <= UINT32_MAX, "VERIFY", "protected entry name too long");
        put32(record, static_cast<uint32_t>(item.first.size()));
        record.insert(record.end(), item.first.begin(), item.first.end());
        put64(record, item.second.size);
        require(item.second.sha256.size() == 64, "VERIFY", "invalid protected entry digest: " + item.first);
        record.insert(record.end(), item.second.sha256.begin(), item.second.sha256.end());
        digest.update(record.data(), record.size());
    }
    return hex(digest.finish());
}
uint32_t requiredAlignment(const ZipEntry& e, bool extractNativeLibs) {
    if (e.directory()) return 1;
    if (e.name == "resources.arsc") return 4;
    if (isNativeLib(e)) return (!extractNativeLibs || e.method == 0) ? 16384 : 1;
    return e.method == 0 ? 4 : 1;
}
bool oldSignature(const std::string& name) {
    std::string s = name; std::transform(s.begin(), s.end(), s.begin(), [](unsigned char c) { return std::toupper(c); });
    if (s.rfind("META-INF/", 0) != 0 || s.find('/', 9) != std::string::npos) return false;
    if (s == "META-INF/MANIFEST.MF" || s.rfind("META-INF/SIG-", 0) == 0) return true;
    for (const std::string suffix : {".SF", ".RSA", ".DSA", ".EC"}) if (s.size() >= suffix.size() && s.compare(s.size() - suffix.size(), suffix.size(), suffix) == 0) return true;
    return false;
}
std::vector<std::string> ZipArchive::dexNames() const {
    std::map<int, std::string> dexes; std::regex pattern("^classes([2-9]|[1-9][0-9]+)?\\.dex$");
    for (const auto& e : entries_) {
        std::smatch m;
        if (std::regex_match(e.name, m, pattern)) {
            int i = m[1].matched ? std::stoi(m[1].str()) : 1;
            require(i > 0 && i <= 1000 && dexes.emplace(i, e.name).second, "INPUT", "invalid DEX numbering");
        } else if (e.name.rfind("classes", 0) == 0 && e.name.size() >= 4 && e.name.substr(e.name.size() - 4) == ".dex") throw Error("INPUT", 10004, "nonstandard DEX filename");
    }
    require(!dexes.empty() && dexes.begin()->first == 1, "INPUT", "classes.dex is required");
    std::vector<std::string> result; for (const auto& item : dexes) { require(item.first == static_cast<int>(result.size() + 1), "INPUT", "DEX numbering must be contiguous"); result.push_back(item.second); }
    return result;
}
TrackedEntries ZipArchive::precheck(const ItemProgress& onItem) {
    require(find("AndroidManifest.xml") != nullptr, "INPUT", "AndroidManifest.xml missing"); (void)dexNames(); TrackedEntries hashes;
    const size_t total = entries_.size();
    for (size_t i = 0; i < total; ++i) {
        const auto& e = entries_[i];
        require(e.name != "base.apk" && e.name != "BundleConfig.pb" && e.name != "manifest.json" && e.name.rfind("base/manifest/", 0) != 0, "INPUT", "multi-package container is unsupported");
        if (tracked(e)) {
            Sha256 hash;
            stream(e, [&](const uint8_t* p, size_t n) { hash.update(p, n); });
            hashes.emplace(e.name, EntryDigest{e.size, hex(hash.finish())});
        } else {
            stream(e, [](const uint8_t*, size_t) {});
        }
        if (onItem && (((i + 1) & 127) == 0 || i + 1 == total)) onItem(i + 1, total);
    }
    return hashes;
}
TrackedEntries ZipArchive::trackedDigests(const ItemProgress& onItem) {
    TrackedEntries hashes;
    const size_t total = entries_.size();
    for (size_t i = 0; i < total; ++i) {
        const auto& e = entries_[i];
        if (tracked(e)) {
            Sha256 hash;
            stream(e, [&](const uint8_t* p, size_t n) { hash.update(p, n); });
            hashes.emplace(e.name, EntryDigest{e.size, hex(hash.finish())});
        }
        if (onItem && (((i + 1) & 127) == 0 || i + 1 == total)) onItem(i + 1, total);
    }
    return hashes;
}
void verifyTracked(ZipArchive& archive, const TrackedEntries& expected, bool extractNativeLibs, const ItemProgress& onItem) {
    TrackedEntries got = archive.trackedDigests(onItem);
    for (const auto& item : got) {
        require(expected.count(item.first) != 0, "VERIFY", "unexpected protected entry: " + item.first);
    }
    for (const auto& pair : expected) { auto i = got.find(pair.first); require(i != got.end() && i->second.size == pair.second.size && i->second.sha256 == pair.second.sha256, "VERIFY", "protected resource changed: " + pair.first); }
    for (const auto& e : archive.entries()) {
        if (e.name == "resources.arsc") require(e.method == 0, "VERIFY", "resources.arsc must be STORED");
        if (isNativeLib(e) && !extractNativeLibs) require(e.method == 0, "VERIFY", "native library must be STORED when extractNativeLibs=false: " + e.name);
        uint32_t alignment = requiredAlignment(e, extractNativeLibs);
        if (alignment > 1) {
            require(e.method == 0 && e.dataOffset % alignment == 0 && !(e.flags & 8), "VERIFY", "entry storage/alignment invalid: " + e.name);
            const uint64_t extraStart = e.localOffset + 30 + e.name.size();
            Bytes extra = archive.file().read(extraStart, e.dataOffset - extraStart);
            bool hasAlignmentExtra = false;
            for (size_t position = 0; position < extra.size();) {
                require(extra.size() - position >= 4 && u16(extra, position + 2) <= extra.size() - position - 4, "VERIFY", "malformed local alignment extra: " + e.name);
                if (u16(extra, position) == 0xd935) {
                    require(!hasAlignmentExtra && u16(extra, position + 2) >= 2 &&
                            u16(extra, position + 4) == alignment, "VERIFY", "invalid alignment field: " + e.name);
                    hasAlignmentExtra = true;
                }
                position += 4 + u16(extra, position + 2);
            }
            require(hasAlignmentExtra, "VERIFY", "0xd935 alignment extra missing: " + e.name);
        }
    }
}
namespace {
struct OutputEntry { ZipEntry e; uint32_t offset; Bytes extra; };
std::string deflateFile(const std::string& input, const std::string& path, uint32_t& crc, uint32_t& size, uint32_t& packed) {
    ReadFile source(input); require(source.size() < UINT32_MAX, "ZIP_ALIGN", "DEX too large"); size = source.size(); crc = ::crc32(0, Z_NULL, 0);
    WriteFile target(path); z_stream stream{}; require(deflateInit2(&stream, Z_DEFAULT_COMPRESSION, Z_DEFLATED, -MAX_WBITS, 8, Z_DEFAULT_STRATEGY) == Z_OK, "ZIP_ALIGN", "deflate init failed");
    try {
        Bytes in(kStreamBuf), out(kStreamBuf); uint64_t offset = 0; int result;
        do {
            size_t n = std::min<uint64_t>(in.size(), source.size() - offset); source.read(offset, in.data(), n); offset += n; crc = ::crc32(crc, in.data(), static_cast<uInt>(n)); stream.next_in = in.data(); stream.avail_in = static_cast<uInt>(n);
            int flush = offset == source.size() ? Z_FINISH : Z_NO_FLUSH;
            do { stream.next_out = out.data(); stream.avail_out = static_cast<uInt>(out.size()); result = deflate(&stream, flush); require(result == Z_OK || result == Z_STREAM_END, "ZIP_ALIGN", "deflate failed"); target.write(out.data(), out.size() - stream.avail_out); } while (stream.avail_out == 0 || (flush == Z_FINISH && result != Z_STREAM_END));
        } while (result != Z_STREAM_END);
        require(target.position() < UINT32_MAX, "ZIP_ALIGN", "compressed DEX too large"); packed = target.position(); target.sync(); deflateEnd(&stream);
    } catch (...) { deflateEnd(&stream); throw; }
    return path;
}
}
void repackZip(ZipArchive& source, const DexReplacements& dexes, const std::string& output, const std::string& work, bool extractNativeLibs, bool skipNativeLibraries, const ItemProgress& onItem) {
    WriteFile target(output);
    std::vector<OutputEntry> entries;
    entries.reserve(source.entries().size() + dexes.size());
    std::set<std::string> written;
    Bytes copyScratch(kChunk);
    Bytes localBuf;
    localBuf.reserve(512);
    const size_t totalItems = source.entries().size() + dexes.size();
    size_t processed = 0;
    auto writeEntry = [&](ZipEntry e, const std::string& replacement, bool fromSource) {
        const ZipEntry sourceEntry = e;
        std::string compressedPath;
        bool forceDecompress = false;
        if (!replacement.empty()) { compressedPath = deflateFile(replacement, work + "/packed-" + std::to_string(entries.size()), e.crc, e.size, e.compressedSize); e.method = 8; }
        uint32_t align = requiredAlignment(e, extractNativeLibs);
        if (align > 1 && e.method != 0) { forceDecompress = true; e.method = 0; e.compressedSize = e.size; }
        require(target.position() < UINT32_MAX && e.name.size() <= UINT16_MAX, "ZIP_ALIGN", "ZIP32 output bounds exceeded");
        uint32_t offset = target.position();
        Bytes extra;
        if (align > 1) {
            uint32_t pad = (align - ((target.position() + 30 + e.name.size()) % align)) % align;
            // Include the field header and alignment word even for an aligned payload.
            while (pad < 6) pad += align;
            put16(extra, 0xd935); put16(extra, pad - 4); put16(extra, static_cast<uint16_t>(align)); extra.resize(pad, 0);
        }
        e.flags &= 0x0800;
        localBuf.clear();
        put32(localBuf, 0x04034b50); put16(localBuf, 20); put16(localBuf, e.flags); put16(localBuf, e.method);
        put16(localBuf, e.time); put16(localBuf, e.date); put32(localBuf, e.crc); put32(localBuf, e.compressedSize);
        put32(localBuf, e.size); put16(localBuf, e.name.size()); put16(localBuf, extra.size());
        localBuf.insert(localBuf.end(), e.name.begin(), e.name.end());
        append(localBuf, extra);
        target.write(localBuf);
        if (align > 1) require(target.position() % align == 0, "ZIP_ALIGN", "aligned entry offset check failed: " + e.name);
        if (!compressedPath.empty()) { ReadFile f(compressedPath); copyRange(f, 0, f.size(), target, copyScratch); }
        else if (forceDecompress && fromSource) source.stream(sourceEntry, [&](const uint8_t* p, size_t n) { target.write(p, n); });
        else { require(fromSource, "ZIP_ALIGN", "missing DEX replacement"); copyRange(source.file(), e.dataOffset, e.compressedSize, target, copyScratch); }
        entries.push_back(OutputEntry{std::move(e), offset, std::move(extra)});
    };
    for (const auto& entry : source.entries()) {
        ++processed;
        if (oldSignature(entry.name)) {
            if (onItem && ((processed & 127) == 0)) onItem(processed, totalItems);
            continue;
        }
        // Native pass-through bypasses replacements, never ZIP alignment or verification.
        auto d = (skipNativeLibraries && isNativeLib(entry)) ? dexes.end() : dexes.find(entry.name);
        writeEntry(entry, d == dexes.end() ? std::string{} : d->second, true);
        written.insert(entry.name);
        if (onItem && ((processed & 127) == 0)) onItem(processed, totalItems);
    }
    for (const auto& d : dexes) {
        if (!written.count(d.first)) {
            ZipEntry e; e.name = d.first; e.flags = 0x0800;
            writeEntry(e, d.second, false);
        }
    }
    require(entries.size() < 65535 && target.position() < UINT32_MAX, "ZIP_ALIGN", "ZIP32 entry/offset limit exceeded");
    uint32_t cdOffset = target.position();
    Bytes cdBuf;
    cdBuf.reserve(512);
    for (const auto& o : entries) {
        const auto& e = o.e;
        cdBuf.clear();
        put32(cdBuf, 0x02014b50); put16(cdBuf, 0x0314); put16(cdBuf, 20); put16(cdBuf, e.flags);
        put16(cdBuf, e.method); put16(cdBuf, e.time); put16(cdBuf, e.date); put32(cdBuf, e.crc);
        put32(cdBuf, e.compressedSize); put32(cdBuf, e.size); put16(cdBuf, e.name.size());
        put16(cdBuf, o.extra.size()); put16(cdBuf, e.comment.size()); put16(cdBuf, 0); put16(cdBuf, 0);
        put32(cdBuf, e.externalAttributes); put32(cdBuf, o.offset);
        cdBuf.insert(cdBuf.end(), e.name.begin(), e.name.end());
        append(cdBuf, o.extra);
        append(cdBuf, e.comment);
        target.write(cdBuf);
    }
    require(target.position() < UINT32_MAX, "ZIP_ALIGN", "ZIP32 central directory overflow");
    uint32_t cdSize = target.position() - cdOffset;
    Bytes end;
    put32(end, 0x06054b50); put16(end, 0); put16(end, 0); put16(end, entries.size()); put16(end, entries.size());
    put32(end, cdSize); put32(end, cdOffset);
    Bytes comment = slice(source.layout().eocd, 22, source.layout().eocd.size() - 22);
    put16(end, comment.size()); append(end, comment);
    target.write(end);
    target.sync();
    if (onItem) onItem(totalItems, totalItems);
}
}

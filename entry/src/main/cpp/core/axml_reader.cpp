#include "axml_reader.h"
#include <algorithm>
#include <set>

namespace dock {
namespace {
void utf8(std::string& out, uint32_t c) {
    if (c < 0x80) out.push_back(static_cast<char>(c));
    else if (c < 0x800) { out.push_back(0xc0 | (c >> 6)); out.push_back(0x80 | (c & 63)); }
    else if (c < 0x10000) { out.push_back(0xe0 | (c >> 12)); out.push_back(0x80 | ((c >> 6) & 63)); out.push_back(0x80 | (c & 63)); }
    else { out.push_back(0xf0 | (c >> 18)); out.push_back(0x80 | ((c >> 12) & 63)); out.push_back(0x80 | ((c >> 6) & 63)); out.push_back(0x80 | (c & 63)); }
}
uint32_t len8(const Bytes& b, size_t& p, size_t end) {
    require(p < end, "AXML", "truncated UTF-8 string length"); uint32_t n = b[p++];
    if (n & 128) { require(p < end, "AXML", "truncated UTF-8 string length"); n = ((n & 127) << 8) | b[p++]; }
    return n;
}
uint32_t len16(const Bytes& b, size_t& p, size_t end) {
    require(p + 2 <= end, "AXML", "truncated UTF-16 string length"); uint32_t n = u16(b, p); p += 2;
    if (n & 0x8000) { require(p + 2 <= end, "AXML", "truncated UTF-16 string length"); n = ((n & 0x7fff) << 16) | u16(b, p); p += 2; }
    return n;
}
std::vector<std::string> pool(const Bytes& b, size_t start, size_t end, uint16_t header) {
    require(header >= 28, "AXML", "invalid string pool header");
    uint32_t count = u32(b, start + 8), styles = u32(b, start + 12), flags = u32(b, start + 16);
    uint32_t stringsStart = u32(b, start + 20);
    require(count <= 1000000 && uint64_t(header) + uint64_t(count + styles) * 4 <= end - start, "AXML", "invalid string pool indexes");
    require(stringsStart >= header + uint64_t(count + styles) * 4 && stringsStart <= end - start, "AXML", "invalid string pool data offset");
    std::vector<std::string> result; result.reserve(count);
    for (uint32_t i = 0; i < count; ++i) {
        uint32_t offset = u32(b, start + header + size_t(i) * 4);
        require(offset < end - start - stringsStart, "AXML", "invalid string pool offset");
        size_t p = start + stringsStart + offset; std::string s;
        if (flags & 0x100) {
            (void)len8(b, p, end); uint32_t n = len8(b, p, end);
            require(n < end - p && b[p + n] == 0, "AXML", "unterminated UTF-8 string");
            s.assign(reinterpret_cast<const char*>(b.data() + p), n);
        } else {
            uint32_t n = len16(b, p, end);
            require(uint64_t(n) * 2 + 2 <= end - p && u16(b, p + size_t(n) * 2) == 0, "AXML", "unterminated UTF-16 string");
            for (uint32_t k = 0; k < n; ++k) {
                uint32_t c = u16(b, p + size_t(k) * 2);
                if (c >= 0xd800 && c <= 0xdbff) {
                    require(++k < n, "AXML", "invalid UTF-16 surrogate"); uint32_t low = u16(b, p + size_t(k) * 2);
                    require(low >= 0xdc00 && low <= 0xdfff, "AXML", "invalid UTF-16 surrogate"); c = 0x10000 + ((c - 0xd800) << 10) + low - 0xdc00;
                } else require(c < 0xdc00 || c > 0xdfff, "AXML", "invalid UTF-16 surrogate");
                utf8(s, c);
            }
        }
        result.push_back(std::move(s));
    }
    return result;
}
}
PackageIdentity readManifest(const Bytes& b) {
    require(b.size() >= 8 && u16(b, 0) == 3 && u16(b, 2) == 8 && u32(b, 4) == b.size(), "AXML", "manifest is not a complete binary AXML document");
    std::vector<std::string> strings; std::vector<uint32_t> resources; PackageIdentity identity;
    bool manifest = false, version = false; uint32_t minor = 0, major = 0; std::string applicationName;
    auto str = [&](uint32_t i) -> const std::string& { require(i < strings.size(), "AXML", "invalid string index"); return strings[i]; };
    for (size_t p = 8; p < b.size();) {
        require(b.size() - p >= 8, "AXML", "truncated XML chunk"); uint16_t type = u16(b, p), hs = u16(b, p + 2); uint32_t size = u32(b, p + 4);
        require(hs >= 8 && size >= hs && size <= b.size() - p, "AXML", "invalid XML chunk size");
        if (type == 1) { require(strings.empty(), "AXML", "duplicate string pool"); strings = pool(b, p, p + size, hs); }
        else if (type == 0x180) {
            require(hs == 8 && (size - 8) % 4 == 0 && resources.empty(), "AXML", "invalid resource map");
            for (size_t k = p + 8; k < p + size; k += 4) resources.push_back(u32(b, k));
        } else if (type == 0x102) {
            require(hs >= 16 && size >= 36, "AXML", "invalid start element");
            std::string tag = str(u32(b, p + 20));
            if (!manifest) { require(tag == "manifest", "AXML", "first element must be manifest"); manifest = true; }
            uint16_t start = u16(b, p + 24), itemSize = u16(b, p + 26), count = u16(b, p + 28);
            require(itemSize >= 20 && start >= 20 && uint64_t(16) + start + uint64_t(count) * itemSize <= size, "AXML", "invalid attribute table");
            std::set<std::pair<uint32_t, uint32_t>> seen;
            for (uint16_t k = 0; k < count; ++k) {
                size_t a = p + 16 + start + size_t(k) * itemSize; uint32_t ns = u32(b, a), name = u32(b, a + 4), raw = u32(b, a + 8), data = u32(b, a + 16); uint8_t valueType = b[a + 15];
                require(u16(b, a + 12) == 8 && b[a + 14] == 0 && seen.emplace(ns, name).second, "AXML", "invalid or duplicate attribute");
                std::string key = str(name); uint32_t id = name < resources.size() ? resources[name] : 0;
                auto value = [&]() -> std::string { if (valueType == 3) return str(data); if (raw != UINT32_MAX) return str(raw); return {}; };
                if (tag == "manifest" && key == "package" && ns == UINT32_MAX) { identity.packageName = value(); }
                if (tag == "manifest" && key == "split" && ns == UINT32_MAX) require(value().empty(), "AXML", "split APK is not supported");
                if (tag == "manifest" && (id == 0x0101021b || id == 0x01010576)) {
                    require(valueType == 0x10 || valueType == 0x11, "AXML", "version code must be a literal integer");
                    if (id == 0x0101021b) { minor = data; version = true; } else major = data;
                }
                if (tag == "manifest" && id == 0x0101021c) {
                    identity.versionName = value();
                }
                if (tag == "application" && id == 0x01010003 && valueType == 3) {
                    applicationName = str(data);
                }
                if (tag == "application" && id == 0x010104ea) {
                    // Literal bool/int: honor its value; resource reference (@bool/...): conservatively
                    // assume false so .so libraries are stored uncompressed and 16 KiB aligned.
                    identity.extractNativeLibs = (valueType == 0x12 || valueType == 0x10 || valueType == 0x11) ? (data != 0) : false;
                }
            }
        }
        p += size;
    }
    require(manifest && !identity.packageName.empty() && version, "AXML", "package/versionCode missing");
    identity.versionCode = (uint64_t(major) << 32) | minor;
    if (!applicationName.empty()) {
        std::string name = applicationName;
        if (name[0] == '.') name = identity.packageName + name;
        else if (name.find('.') == std::string::npos) name = identity.packageName + "." + name;
        std::replace(name.begin(), name.end(), '.', '/');
        identity.applicationClass = "L" + name + ";";
    }
    return identity;
}
}

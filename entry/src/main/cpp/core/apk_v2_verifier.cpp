#include "apk_v2_verifier.h"
#include <algorithm>
#include <cstring>
#include <set>
namespace dock {
namespace {
struct Cursor {
    const Bytes& bytes;
    size_t position = 0;
    Bytes field() { uint32_t n = u32(bytes, position); position += 4; require(n <= bytes.size() - position, "VERIFY", "length-prefixed v2 field is truncated"); Bytes result = slice(bytes, position, n); position += n; return result; }
    uint32_t integer() { uint32_t n = u32(bytes, position); position += 4; return n; }
    void done() const { require(position == bytes.size(), "VERIFY", "unexpected extra v2 data"); }
};
}
void verifyFinalApk(const std::string& path, const PackageIdentity& identity, const TrackedEntries& resources, const Bytes& expectedCertificate, const ItemProgress& onProgress) {
    ZipArchive archive(path);
    // Gate 1: independently reopened ZIP, no legacy v1 signature entries.
    for (const auto& e : archive.entries()) require(!oldSignature(e.name), "VERIFY", "old META-INF signature remains");
    // Gate 2: EOCD, leading/trailing sizes, accepted pairs and block alignment.
    const auto& file = archive.file(); const auto& layout = archive.layout(); require(layout.cdOffset >= 32, "VERIFY", "APK signing block missing"); Bytes footer = file.read(layout.cdOffset - 24, 24);
    require(std::memcmp(footer.data() + 8, "APK Sig Block 42", 16) == 0, "VERIFY", "APK signing block magic missing"); uint64_t size = u64(footer, 0);
    require(size >= 24 && size <= layout.cdOffset - 8 && size + 8 <= kChunk && (size + 8) % 4096 == 0, "VERIFY", "invalid APK signing block size/alignment"); uint64_t blockStart = layout.cdOffset - size - 8; Bytes block = file.read(blockStart, size + 8); require(u64(block, 0) == size, "VERIFY", "APK signing block size fields differ");
    Bytes value; std::set<uint32_t> ids;
    for (size_t p = 8; p < block.size() - 24;) {
        uint64_t n = u64(block, p); p += 8; require(n >= 4 && n <= block.size() - 24 - p, "VERIFY", "truncated APK signing pair"); uint32_t id = u32(block, p); require((id == kV2Id || id == kPaddingId) && ids.insert(id).second, "VERIFY", "duplicate, v3 or unknown APK signing block");
        if (id == kV2Id) value = slice(block, p + 4, n - 4); else require(std::all_of(block.begin() + p + 4, block.begin() + p + n, [](uint8_t b) { return b == 0; }), "VERIFY", "invalid signing block padding"); p += n;
    }
    require(!value.empty(), "VERIFY", "v2 signing block missing"); Cursor v{value}; Bytes signers = v.field(); v.done(); Cursor ss{signers}; Bytes signer = ss.field(); ss.done(); Cursor sc{signer}; Bytes signedData = sc.field(), signatures = sc.field(), publicKey = sc.field(); sc.done(); Cursor sd{signedData}; Bytes digests = sd.field(), certificates = sd.field(), attributes = sd.field(); sd.done(); require(attributes.empty(), "VERIFY", "unexpected additional signing attributes");
    Cursor dc{digests}; Bytes digestRecord = dc.field(); dc.done(); Cursor dr{digestRecord}; require(dr.integer() == kSignatureId, "VERIFY", "wrong content digest algorithm"); Bytes digest = dr.field(); dr.done();
    // Gate 3: reread all three protected sections from the final APK.
    require(digest.size() == 32 && digest == contentDigest(file, layout, blockStart, [&](size_t done, size_t total) {
        if (onProgress && total > 0) onProgress(done * 40 / total, 100);
    }), "VERIFY", "v2 chunked content digest differs");
    // Gate 4: algorithm agreement, self-signed RSA certificate, SPKI and identity.
    Cursor cc{certificates}; Bytes certificate = cc.field(); cc.done(); Cursor sigs{signatures}; Bytes signatureRecord = sigs.field(); sigs.done(); Cursor sr{signatureRecord}; require(sr.integer() == kSignatureId, "VERIFY", "signature/digest algorithm mismatch"); Bytes signature = sr.field(); sr.done();
    require(certificate == expectedCertificate, "VERIFY", "persistent certificate fingerprint differs"); verifyCertificate(certificate, publicKey); verifyRsaSignature(publicKey, signedData, signature);
    // Gate 5: read the final binary manifest, preserving the full uint64 identity.
    const ZipEntry* manifest = archive.find("AndroidManifest.xml"); require(manifest != nullptr, "VERIFY", "final manifest missing"); PackageIdentity actual = readManifest(archive.read(*manifest, 16 * kChunk)); require(actual.packageName == identity.packageName && actual.versionCode == identity.versionCode, "VERIFY", "packageName/longVersionCode changed");
    // Gate 6: uncompressed resource/library hashes, compression and data offsets.
    verifyTracked(archive, resources, identity.extractNativeLibs, [&](size_t done, size_t total) {
        if (onProgress && total > 0) onProgress(40 + done * 60 / total, 100);
    });
}
}

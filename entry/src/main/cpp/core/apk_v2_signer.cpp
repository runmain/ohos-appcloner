#include "apk_v2_signer.h"
#include <algorithm>
#include <cstring>
namespace dock {
Bytes contentDigest(const ReadFile& file, const ZipLayout& layout, uint64_t blockStart, const ItemProgress& onChunk) {
    require(blockStart <= layout.cdOffset && layout.cdOffset + layout.cdSize == layout.eocdOffset, "VERIFY", "invalid APK digest sections");
    Bytes eocd = layout.eocd; set32(eocd, 16, blockStart); uint64_t chunks = (blockStart + kChunk - 1) / kChunk + (layout.cdSize + kChunk - 1) / kChunk + (eocd.size() + kChunk - 1) / kChunk;
    require(chunks < UINT32_MAX, "SIGN_V2", "too many APK digest chunks"); Sha256 top; Bytes prefix{0x5a}; put32(prefix, chunks); top.update(prefix.data(), prefix.size()); Bytes buffer(kChunk);
    uint64_t doneChunks = 0;
    auto hashChunk = [&](const uint8_t* p, size_t n) {
        Sha256 hash; Bytes header{0xa5}; put32(header, n); hash.update(header.data(), header.size()); hash.update(p, n); Bytes d = hash.finish(); top.update(d.data(), d.size());
        ++doneChunks;
        if (onChunk && ((doneChunks & 7) == 0 || doneChunks == chunks)) onChunk(static_cast<size_t>(doneChunks), static_cast<size_t>(chunks));
    };
    auto range = [&](uint64_t offset, uint64_t count) { while (count != 0) { size_t n = std::min<uint64_t>(count, buffer.size()); file.read(offset, buffer.data(), n); hashChunk(buffer.data(), n); offset += n; count -= n; } };
    range(0, blockStart); range(layout.cdOffset, layout.cdSize);
    for (size_t offset = 0; offset < eocd.size(); offset += kChunk) hashChunk(eocd.data() + offset, std::min(kChunk, eocd.size() - offset));
    return top.finish();
}
void signApkV2(const std::string& input, const std::string& output, Signer& signer, const ItemProgress& onProgress) {
    ReadFile file(input); ZipLayout layout = readZipLayout(file);
    if (layout.cdOffset >= 16) { Bytes tail = file.read(layout.cdOffset - 16, 16); require(std::memcmp(tail.data(), "APK Sig Block 42", 16) != 0, "SIGN_V2", "unsigned APK contains a residual signing block"); }
    Bytes digestRecord; put32(digestRecord, kSignatureId);
    append(digestRecord, lp(contentDigest(file, layout, layout.cdOffset, [&](size_t done, size_t total) {
        if (onProgress && total > 0) onProgress(done, total * 2);
    })));
    Bytes signedData; append(signedData, lp(lp(digestRecord))); append(signedData, lp(lp(signer.certificate()))); append(signedData, lp({}));
    Bytes signature = signer.signSha256Pkcs1v15(signedData); verifyRsaSignature(signer.publicKey(), signedData, signature);
    Bytes signatureRecord; put32(signatureRecord, kSignatureId); append(signatureRecord, lp(signature)); Bytes signerData; append(signerData, lp(signedData)); append(signerData, lp(lp(signatureRecord))); append(signerData, lp(signer.publicKey())); Bytes value = lp(lp(signerData));
    Bytes pairs; put64(pairs, 4 + value.size()); put32(pairs, kV2Id); append(pairs, value); size_t total = pairs.size() + 32; size_t pad = (4096 - total % 4096) % 4096;
    if (pad != 0) { if (pad < 12) pad += 4096; put64(pairs, pad - 8); put32(pairs, kPaddingId); pairs.resize(pairs.size() + pad - 12, 0); }
    Bytes block; put64(block, pairs.size() + 24); append(block, pairs); put64(block, pairs.size() + 24); const char magic[] = "APK Sig Block 42"; block.insert(block.end(), magic, magic + 16);
    require(block.size() % 4096 == 0 && layout.cdOffset + block.size() < UINT32_MAX, "SIGN_V2", "APK signing block alignment/offset limit failed");
    WriteFile target(output); Bytes scratch(kChunk);
    copyRange(file, 0, layout.cdOffset, target, scratch);
    target.write(block);
    copyRange(file, layout.cdOffset, layout.cdSize, target, scratch);
    Bytes eocd = layout.eocd; set32(eocd, 16, layout.cdOffset + block.size()); target.write(eocd); target.sync();
    if (onProgress) onProgress(2, 2);
}
}

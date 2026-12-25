#pragma once
#include "huks_signer.h"
#include "zip_repacker.h"
namespace dock {
constexpr uint32_t kV2Id = 0x7109871a;
constexpr uint32_t kPaddingId = 0x42726577;
constexpr uint32_t kSignatureId = 0x0103;
Bytes contentDigest(const ReadFile& file, const ZipLayout& layout, uint64_t signingBlockStart, const ItemProgress& onChunk = {});
void signApkV2(const std::string& unsignedApk, const std::string& signedApk, Signer& signer, const ItemProgress& onProgress = {});
}

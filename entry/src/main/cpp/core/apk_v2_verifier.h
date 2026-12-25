#pragma once
#include "axml_reader.h"
#include "apk_v2_signer.h"
namespace dock {
void verifyFinalApk(const std::string& path, const PackageIdentity& expectedIdentity, const TrackedEntries& resources, const Bytes& expectedCertificate, const ItemProgress& onProgress = {});
}

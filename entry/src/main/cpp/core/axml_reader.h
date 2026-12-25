#pragma once
#include "common.h"
namespace dock {
struct PackageIdentity {
    std::string packageName;
    uint64_t versionCode = 0;
    std::string versionName;
    bool extractNativeLibs = true;
};
PackageIdentity readManifest(const Bytes& axml);
}

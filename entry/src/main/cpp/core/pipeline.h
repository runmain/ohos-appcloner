#pragma once
#include "common.h"
namespace dock {
struct ProgressEvent { int step = 1; int totalSteps = 5; int percent = 0; std::string message; };
struct GenerateOptions {
    std::string inputApkPath, outputApkPath, workDirPath, certStoragePath;
    Bytes runtimeHelperDex;
    int ratioTenths = 0;
    bool skipNativeLibraries = false;
};
struct GenerateReport {
    std::string outputApkPath, packageName, versionCode, versionName, helperDexMode, certificateSha256, inputSha256, outputSha256;
    uint32_t patchedActivities = 0, patchedApplication = 0, trackedEntryCount = 0, protectedEntryCount = 0;
    std::string manifestSha256, protectedContentSha256;
    uint64_t manifestBytes = 0;
    bool manifestVerified = false;
    bool v2Verified = false;
    bool skipNativeLibraries = false;
    uint32_t nativeLibrariesPreserved = 0;
    int64_t elapsedMs = 0;
};
GenerateReport generatePatchedApk(const GenerateOptions& options, const std::function<void(const ProgressEvent&)>& progress = {});
std::string reportJson(const GenerateReport& report);
std::string jsonString(const std::string& value);
}

#include "pipeline.h"
#include "apk_v2_verifier.h"
#include "dex_transformer.h"
#include <chrono>
#include <cerrno>
#include <cstring>
#include <cstdio>
#include <fcntl.h>
#include <mutex>
#include <sys/stat.h>
#include <unistd.h>
namespace dock {
namespace {
std::mutex pipelineMutex;
bool inside(const std::filesystem::path& child, const std::filesystem::path& parent) {
    auto c = child.begin(); for (auto p = parent.begin(); p != parent.end(); ++p, ++c) if (c == child.end() || *c != *p) return false; return true;
}
int renameExclusive(const std::string& source, const std::string& target) {
#ifdef __APPLE__
    return ::renamex_np(source.c_str(), target.c_str(), RENAME_EXCL);
#else
    return ::renameat2(AT_FDCWD, source.c_str(), AT_FDCWD, target.c_str(), RENAME_NOREPLACE);
#endif
}
}
GenerateReport generatePatchedApk(const GenerateOptions& options, const std::function<void(const ProgressEvent&)>& callback) {
    std::unique_lock<std::mutex> lock(pipelineMutex, std::try_to_lock); require(lock.owns_lock(), "INPUT", "one generation operation is already running", 10005);
    const auto start = std::chrono::steady_clock::now();
    require(options.ratioTenths >= 0 && options.ratioTenths <= 999, "INPUT", "ratioTenths must be an integer in 0..999");
    for (const auto& p : {options.inputApkPath, options.outputApkPath, options.workDirPath, options.certStoragePath}) require(!p.empty() && std::filesystem::path(p).is_absolute(), "INPUT", "all pipeline paths must be absolute");
    auto input = std::filesystem::canonical(options.inputApkPath), output = std::filesystem::weakly_canonical(options.outputApkPath), work = std::filesystem::weakly_canonical(options.workDirPath), cert = std::filesystem::weakly_canonical(options.certStoragePath);
    require(input != output && input != cert && output != cert && !inside(input, work) && !inside(output, work) && !inside(cert, work), "INPUT", "input/output/work/signing paths must be isolated");
    require(!std::filesystem::exists(output) && !std::filesystem::is_symlink(std::filesystem::symlink_status(options.outputApkPath)), "INPUT", "output already exists; successful history is immutable");
    require(!std::filesystem::exists(work) && !std::filesystem::is_symlink(std::filesystem::symlink_status(options.workDirPath)), "INPUT", "work directory must be exclusive and absent");
    std::filesystem::create_directories(output.parent_path()); std::filesystem::create_directories(work.parent_path()); require(std::filesystem::create_directory(work), "INPUT", "cannot create exclusive work directory"); ::chmod(work.c_str(), 0700);
    bool outputOwned = false, pendingOwned = false;
    const std::string pendingPath = output.string() + ".pending-" + work.filename().string();
    auto cleanup = [&](bool failure) {
        if (failure && outputOwned) require(::unlink(output.c_str()) == 0 || errno == ENOENT, "VERIFY", "cannot remove failed output");
        if (pendingOwned) require(::unlink(pendingPath.c_str()) == 0 || errno == ENOENT, "VERIFY", "cannot remove owned pending output");
        std::error_code error; std::filesystem::remove_all(work, error); require(!error, "VERIFY", "cannot clean exclusive work directory");
    };
    auto progress = [&](int step, int percent, const std::string& message) { if (callback) callback(ProgressEvent{step,5,percent,message}); };
    try {
        GenerateReport report; report.outputApkPath = output.string(); report.inputSha256 = fileSha256(input.string());
        progress(1, 5, "预检 ZIP 与包身份"); ZipArchive source(input.string()); TrackedEntries resources = source.precheck(); const auto* manifest = source.find("AndroidManifest.xml"); PackageIdentity identity = readManifest(source.read(*manifest, 16 * kChunk));
        report.packageName = identity.packageName; report.versionCode = std::to_string(identity.versionCode); report.trackedEntryCount = resources.size();
        progress(2, 20, "跨 DEX 分析与 Activity 插桩"); DexResult dex = transformDexes(source, options.runtimeHelperDex, options.ratioTenths, work.string()); report.patchedActivities = dex.patchedActivities; report.helperDexMode = dex.helperDexMode;
        progress(3, 45, "流式重打包与资源/原生库对齐"); std::string unsignedPath = (work / "aligned.apk").string(), signedPath = (work / "signed.apk").string(); repackZip(source, dex.replacements, unsignedPath, work.string(), identity.extractNativeLibs); { ZipArchive aligned(unsignedPath); verifyTracked(aligned, resources, identity.extractNativeLibs); }
        progress(4, 65, "持久设备身份与 APK v2 签名"); auto signer = createSigner(cert.string()); report.certificateSha256 = hex(sha256(signer->certificate())); signApkV2(unsignedPath, signedPath, *signer);
        progress(5, 85, "回读验证全部六项交付门禁");
        // Cache and persistent files can be distinct mounts on HarmonyOS. Copy
        // to an exclusive sibling first, then atomically rename without overwrite.
        { WriteFile pending(pendingPath); pendingOwned = true; ReadFile signedFile(signedPath); copyRange(signedFile, 0, signedFile.size(), pending); pending.sync(); }
        const int publishResult = renameExclusive(pendingPath, output.string());
        const int publishError = errno;
        require(publishResult == 0, "VERIFY", "atomic no-overwrite publish failed: " + std::string(std::strerror(publishError)));
        pendingOwned = false; outputOwned = true;
        verifyFinalApk(output.string(), identity, resources, signer->certificate()); require(fileSha256(input.string()) == report.inputSha256, "VERIFY", "original input changed during generation"); report.outputSha256 = fileSha256(output.string()); report.v2Verified = true; syncDirectory(output.parent_path()); cleanup(false);
        report.elapsedMs = std::chrono::duration_cast<std::chrono::milliseconds>(std::chrono::steady_clock::now() - start).count(); progress(5,100,"生成已验证，等待导出"); return report;
    } catch (...) { cleanup(true); throw; }
}
std::string jsonString(const std::string& s) {
    constexpr char h[] = "0123456789abcdef"; std::string out = "\"";
    for (unsigned char c : s) { if (c == '"' || c == '\\') { out.push_back('\\'); out.push_back(c); } else if (c < 32) { out += "\\u00"; out.push_back(h[c >> 4]); out.push_back(h[c & 15]); } else out.push_back(c); }
    return out + "\"";
}
std::string reportJson(const GenerateReport& r) {
    return "{\"outputApkPath\":" + jsonString(r.outputApkPath) + ",\"packageName\":" + jsonString(r.packageName) + ",\"versionCode\":" + jsonString(r.versionCode) + ",\"patchedActivities\":" + std::to_string(r.patchedActivities) + ",\"helperDexMode\":" + jsonString(r.helperDexMode) + ",\"trackedEntryCount\":" + std::to_string(r.trackedEntryCount) + ",\"v2Verified\":" + (r.v2Verified ? "true" : "false") + ",\"certificateSha256\":" + jsonString(r.certificateSha256) + ",\"inputSha256\":" + jsonString(r.inputSha256) + ",\"outputSha256\":" + jsonString(r.outputSha256) + ",\"elapsedMs\":" + std::to_string(r.elapsedMs) + "}";
}
}

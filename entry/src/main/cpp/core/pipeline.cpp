#include "pipeline.h"
#include "apk_v2_verifier.h"
#include "dex_transformer.h"
#include <algorithm>
#include <cctype>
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
const ZipEntry* sourceCertificate(ZipArchive& source) {
    for (const auto& entry : source.entries()) {
        if (entry.directory()) continue;
        std::string upper = entry.name;
        std::transform(upper.begin(), upper.end(), upper.begin(), [](unsigned char c) { return static_cast<char>(std::toupper(c)); });
        if (upper.rfind("META-INF/", 0) != 0 || upper.find('/', 9) != std::string::npos) continue;
        if (upper.size() >= 4 && (upper.compare(upper.size() - 4, 4, ".RSA") == 0 ||
                                  upper.compare(upper.size() - 4, 4, ".DSA") == 0 ||
                                  upper.compare(upper.size() - 4, 4, ".EC") == 0)) {
            return &entry;
        }
    }
    return nullptr;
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
    int lastStep = 0;
    int lastPercent = -1;
    auto lastEmit = std::chrono::steady_clock::now() - std::chrono::seconds(1);
    auto progress = [&](int step, int percent, const std::string& message, bool force = false) {
        if (!callback) return;
        if (step < lastStep) return;
        if (percent < lastPercent) percent = lastPercent;
        if (percent > 100) percent = 100;
        const auto now = std::chrono::steady_clock::now();
        const bool stepChanged = step != lastStep;
        if (!force && !stepChanged && percent != 100) {
            if (percent == lastPercent) return;
            if (now - lastEmit < std::chrono::milliseconds(150)) return;
        }
        lastStep = step;
        lastPercent = percent;
        lastEmit = now;
        callback(ProgressEvent{step, 5, percent, message});
    };
    auto rangeProgress = [&](int step, int startPct, int endPct, size_t done, size_t total, const std::string& prefix) {
        if (total == 0) return;
        int pct = startPct + static_cast<int>((static_cast<uint64_t>(done) * static_cast<uint64_t>(endPct - startPct)) / total);
        progress(step, pct, prefix + " (" + std::to_string(done) + "/" + std::to_string(total) + ")");
    };
    try {
        GenerateReport report; report.outputApkPath = output.string();
        progress(1, 5, "预检 ZIP 与包身份", true);
        report.inputSha256 = fileSha256(input.string());
        ZipArchive source(input.string());
        TrackedEntries resources = source.precheck([&](size_t done, size_t total) {
            rangeProgress(1, 8, 18, done, total, "预检 ZIP 条目与资源摘要");
        });
        progress(1, 19, "解析 AndroidManifest 包身份", true);
        const auto* manifest = source.find("AndroidManifest.xml");
        PackageIdentity identity = readManifest(source.read(*manifest, 16 * kChunk));
        report.packageName = identity.packageName; report.versionCode = std::to_string(identity.versionCode); report.versionName = identity.versionName; report.trackedEntryCount = resources.size(); report.skipNativeLibraries = options.skipNativeLibraries;
        for (const auto& entry : source.entries()) if (isNativeLib(entry)) ++report.nativeLibrariesPreserved;
        const auto manifestDigest = resources.find("AndroidManifest.xml");
        require(manifestDigest != resources.end(), "VERIFY", "input manifest missing from protected entry set");
        report.manifestSha256 = manifestDigest->second.sha256;
        report.manifestBytes = manifestDigest->second.size;
        report.protectedContentSha256 = trackedEntriesSha256(resources);
        report.protectedEntryCount = static_cast<uint32_t>(resources.size());

        progress(2, 20, "跨 DEX 分析与运行时注入", true);
        DexResult dex = transformDexes(source, options.runtimeHelperDex, options.ratioTenths, identity.applicationClass, work.string(), [&](size_t done, size_t total) {
            rangeProgress(2, 21, 43, done, total, "分析与插桩 DEX");
        });
        report.patchedActivities = dex.patchedActivities; report.patchedApplication = dex.patchedApplication; report.helperDexMode = dex.helperDexMode;
        if (const ZipEntry* certificate = sourceCertificate(source)) {
            require(certificate->size <= kChunk, "VERIFY", "source signing certificate is too large");
            Bytes certificateBytes = source.read(*certificate, kChunk);
            std::string certificatePath = (work / "original_cert.rsa").string();
            { WriteFile output(certificatePath); output.write(certificateBytes); output.sync(); }
            dex.replacements[kOriginalCertificateAsset] = certificatePath;
        }

        progress(3, 45, "流式重打包与资源/原生库对齐", true);
        std::string unsignedPath = (work / "aligned.apk").string(), signedPath = (work / "signed.apk").string();
        repackZip(source, dex.replacements, unsignedPath, work.string(), identity.extractNativeLibs, options.skipNativeLibraries, [&](size_t done, size_t total) {
            rangeProgress(3, 46, 63, done, total, "流式写入与对齐条目");
        });

        progress(4, 65, "持久设备身份与 APK v2 签名", true);
        auto signer = createSigner(cert.string());
        report.certificateSha256 = hex(sha256(signer->certificate()));
        signApkV2(unsignedPath, signedPath, *signer, [&](size_t done, size_t total) {
            rangeProgress(4, 66, 83, done, total, "计算 v2 分块摘要并写入签名块");
        });

        progress(5, 85, "发布产物并回读验证六项门禁", true);
        // Prefer O(1) atomic exclusive rename when work and output share a mount;
        // fall back to exclusive sibling copy + rename across distinct mounts.
        int publishResult = renameExclusive(signedPath, output.string());
        int publishError = errno;
        if (publishResult != 0 && publishError == EXDEV) {
            { WriteFile pending(pendingPath); pendingOwned = true; ReadFile signedFile(signedPath); copyRange(signedFile, 0, signedFile.size(), pending); pending.sync(); }
            publishResult = renameExclusive(pendingPath, output.string());
            publishError = errno;
        }
        require(publishResult == 0, "VERIFY", "atomic no-overwrite publish failed: " + std::string(std::strerror(publishError)));
        pendingOwned = false; outputOwned = true;
        verifyFinalApk(output.string(), identity, resources, signer->certificate(), [&](size_t done, size_t total) {
            rangeProgress(5, 86, 97, done, total, "回读校验签名与受保护资源");
        });
        report.manifestVerified = true;
        progress(5, 98, "核对输入输出文件指纹", true);
        require(fileSha256(input.string()) == report.inputSha256, "VERIFY", "original input changed during generation");
        report.outputSha256 = fileSha256(output.string());
        report.v2Verified = true;
        syncDirectory(output.parent_path());
        cleanup(false);
        report.elapsedMs = std::chrono::duration_cast<std::chrono::milliseconds>(std::chrono::steady_clock::now() - start).count();
        progress(5, 100, "生成已验证，等待导出", true);
        return report;
    } catch (...) { cleanup(true); throw; }
}
std::string jsonString(const std::string& s) {
    constexpr char h[] = "0123456789abcdef"; std::string out = "\"";
    for (unsigned char c : s) { if (c == '"' || c == '\\') { out.push_back('\\'); out.push_back(c); } else if (c < 32) { out += "\\u00"; out.push_back(h[c >> 4]); out.push_back(h[c & 15]); } else out.push_back(c); }
    return out + "\"";
}
std::string reportJson(const GenerateReport& r) {
    return "{\"outputApkPath\":" + jsonString(r.outputApkPath) + ",\"packageName\":" + jsonString(r.packageName) + ",\"versionCode\":" + jsonString(r.versionCode) + ",\"versionName\":" + jsonString(r.versionName) + ",\"patchedActivities\":" + std::to_string(r.patchedActivities) + ",\"patchedApplication\":" + std::to_string(r.patchedApplication) + ",\"helperDexMode\":" + jsonString(r.helperDexMode) + ",\"trackedEntryCount\":" + std::to_string(r.trackedEntryCount) + ",\"v2Verified\":" + (r.v2Verified ? "true" : "false") + ",\"skipNativeLibraries\":" + (r.skipNativeLibraries ? "true" : "false") + ",\"nativeLibrariesPreserved\":" + std::to_string(r.nativeLibrariesPreserved) + ",\"certificateSha256\":" + jsonString(r.certificateSha256) + ",\"inputSha256\":" + jsonString(r.inputSha256) + ",\"outputSha256\":" + jsonString(r.outputSha256) + ",\"manifestSha256\":" + jsonString(r.manifestSha256) + ",\"manifestBytes\":" + std::to_string(r.manifestBytes) + ",\"manifestVerified\":" + (r.manifestVerified ? "true" : "false") + ",\"protectedContentSha256\":" + jsonString(r.protectedContentSha256) + ",\"protectedEntryCount\":" + std::to_string(r.protectedEntryCount) + ",\"elapsedMs\":" + std::to_string(r.elapsedMs) + "}";
}
}

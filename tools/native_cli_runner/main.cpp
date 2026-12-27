#include "pipeline.h"
#include <iostream>
#include <charconv>
#include <cstring>
#include <unistd.h>
int main(int argc, char** argv) {
    try {
        dock::require(argc >= 6 && argc <= 8, "INPUT", "usage: native_cli_runner <input.apk> <output.apk> <ratio-tenths> <runtime_helper.dex> <certificate.der> [exclusive-work-dir] [skip-native-libraries 0|1]");
        const std::string ratioText = argv[3]; int ratio = -1;
        dock::require(!ratioText.empty() && ratioText.find_first_not_of("0123456789") == std::string::npos, "INPUT", "ratioTenths must be decimal digits 0..999"); auto parsed = std::from_chars(ratioText.data(), ratioText.data() + ratioText.size(), ratio);
        dock::require(parsed.ec == std::errc{} && parsed.ptr == ratioText.data() + ratioText.size() && ratio >= 0 && ratio <= 999, "INPUT", "ratioTenths must be an integer 0..999");
        dock::GenerateOptions options; options.inputApkPath = std::filesystem::absolute(argv[1]).string(); options.outputApkPath = std::filesystem::absolute(argv[2]).string(); options.certStoragePath = std::filesystem::absolute(argv[5]).string(); options.workDirPath = argc >= 7 ? std::filesystem::absolute(argv[6]).string() : options.outputApkPath + ".work-" + std::to_string(::getpid()); options.runtimeHelperDex = dock::readFile(argv[4], dock::kChunk); options.ratioTenths = ratio;
        if (argc == 8) { dock::require(std::string(argv[7]) == "0" || std::string(argv[7]) == "1", "INPUT", "skip-native-libraries must be 0 or 1"); options.skipNativeLibraries = argv[7][0] == '1'; }
        auto report = dock::generatePatchedApk(options, [](const dock::ProgressEvent& e) { std::cerr << '[' << e.step << "/5] " << e.percent << "% " << e.message << '\n'; }); std::cout << dock::reportJson(report) << '\n'; return 0;
    } catch (const dock::Error& e) { std::cerr << "{\"stage\":" << dock::jsonString(e.stage) << ",\"code\":" << e.code << ",\"message\":" << dock::jsonString(e.what()) << "}\n"; return 1; }
    catch (const std::exception& e) { std::cerr << "{\"stage\":\"INPUT\",\"code\":10099,\"message\":" << dock::jsonString(e.what()) << "}\n"; return 1; }
}

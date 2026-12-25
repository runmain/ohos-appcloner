#pragma once
#include "zip_repacker.h"
namespace dock {
constexpr char kRuntimeClass[] = "Lcom/appcloner/dockpadding/runtime/DockPaddingRuntime;";
constexpr char kMathClass[] = "Lcom/appcloner/dockpadding/core/DockPaddingMath;";
struct DexResult { DexReplacements replacements; uint32_t patchedActivities = 0; std::string helperDexMode; };
DexResult transformDexes(ZipArchive& input, const Bytes& helper, int ratioTenths, const std::string& workDir, const ItemProgress& onItem = {});
void validateDex(const Bytes& bytes);
}

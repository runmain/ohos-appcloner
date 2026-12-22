#include "slicer/common.h"
#include "common.h"
#include <sstream>
namespace slicer {
void set_logger(logger_type) { }
void _checkFailed(const char* expression, int line, const char* file) {
    throw dock::Error("DEX", 20010, std::string("slicer validation: ") + expression + " at " + file + ":" + std::to_string(line));
}
void _checkFailedOp(const void*, const void*, const char* op, const char* suffix, int line, const char* file) { _checkFailed((std::string(suffix) + op).c_str(), line, file); }
void _checkFailedOp(uint32_t, uint32_t, const char* op, const char* suffix, int line, const char* file) { _checkFailed((std::string(suffix) + op).c_str(), line, file); }
void _weakCheckFailed(const char* expression, int line, const char* file) { _checkFailed(expression, line, file); }
void _fatal(const std::string& message) { throw dock::Error("DEX", 20011, message); }
}

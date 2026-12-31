#pragma once

// 跨平台兼容层：把 MSVC 特有的 CRT 函数映射到 POSIX 等价物。

#include <ctime>

#if defined(_WIN32)
#define EGOPAY_LOCALTIME(_tm, _t) (::localtime_s((_tm), (_t)) == 0)
#else
#define EGOPAY_LOCALTIME(_tm, _t) (::localtime_r((_t), (_tm)) != nullptr)
#endif

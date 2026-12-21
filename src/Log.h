#pragma once

#include <cstdarg>

namespace exgw
{

void Log(const char* fmt, ...);
void LogV(const char* fmt, va_list args);
void CloseLog();

} // namespace exgw

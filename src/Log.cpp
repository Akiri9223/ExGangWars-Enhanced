#include "Log.h"

#include <windows.h>

#include <cstdio>
#include <cstring>

namespace exgw
{

namespace
{
SRWLOCK g_logLock = SRWLOCK_INIT;
HANDLE g_logFile = INVALID_HANDLE_VALUE;

void EnsureLogOpen()
{
    if (g_logFile != INVALID_HANDLE_VALUE)
        return;

    char modulePath[MAX_PATH]{};
    GetModuleFileNameA(nullptr, modulePath, MAX_PATH);
    char* slash = std::strrchr(modulePath, '\\');
    if (!slash)
        slash = std::strrchr(modulePath, '/');
    if (slash)
        slash[1] = '\0';
    else
        modulePath[0] = '\0';

    char filePath[MAX_PATH]{};
    _snprintf_s(filePath, sizeof(filePath), _TRUNCATE, "%sExGangWarsEnhanced.log", modulePath);
    g_logFile = CreateFileA(filePath, GENERIC_WRITE,
        FILE_SHARE_READ | FILE_SHARE_WRITE, nullptr,
        OPEN_ALWAYS, FILE_ATTRIBUTE_NORMAL, nullptr);
    if (g_logFile != INVALID_HANDLE_VALUE)
    {
        SetFilePointer(g_logFile, 0, nullptr, FILE_END);
        // Write UTF-8 BOM once when the file is empty. This keeps Chinese
        // comments/messages readable in editors without interfering with logs.
        LARGE_INTEGER size{};
        if (GetFileSizeEx(g_logFile, &size) && size.QuadPart == 0)
        {
            static const unsigned char bom[3] = { 0xEF, 0xBB, 0xBF };
            DWORD written = 0;
            WriteFile(g_logFile, bom, sizeof(bom), &written, nullptr);
        }
    }
}
} // namespace

void LogV(const char* fmt, va_list args)
{
    char message[2048];
    vsnprintf_s(message, sizeof(message), _TRUNCATE, fmt, args);

    char line[2300];
    SYSTEMTIME time{};
    GetLocalTime(&time);
    _snprintf_s(line, sizeof(line), _TRUNCATE, "[%02u:%02u:%02u] [Enhanced] %s\r\n",
        time.wHour, time.wMinute, time.wSecond, message);

    AcquireSRWLockExclusive(&g_logLock);
    EnsureLogOpen();
    if (g_logFile != INVALID_HANDLE_VALUE)
    {
        DWORD written = 0;
        WriteFile(g_logFile, line, static_cast<DWORD>(std::strlen(line)), &written, nullptr);
        // Do not call FlushFileBuffers for every line. A full zone scan emits
        // hundreds of lines; per-line flushing stalled the game for >10 seconds
        // on the test machine. WriteFile data is available to readers via the
        // OS file cache without a disk flush.
    }
    ReleaseSRWLockExclusive(&g_logLock);
}

void Log(const char* fmt, ...)
{
    va_list args;
    va_start(args, fmt);
    LogV(fmt, args);
    va_end(args);
}

void CloseLog()
{
    AcquireSRWLockExclusive(&g_logLock);
    if (g_logFile != INVALID_HANDLE_VALUE)
    {
        CloseHandle(g_logFile);
        g_logFile = INVALID_HANDLE_VALUE;
    }
    ReleaseSRWLockExclusive(&g_logLock);
}

} // namespace exgw

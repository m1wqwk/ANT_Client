#include "ant_logger.h"
#include <windows.h>
#include <fstream>
#include <chrono>
#include <iomanip>

void AntLogger::Write(AntLogLevel lvl, const std::wstring& msg) {
    wchar_t tmp[MAX_PATH];
    GetTempPathW(MAX_PATH, tmp);
    std::wstring path = std::wstring(tmp) + L"ant_core_log.txt";

    std::wofstream file(path, std::ios::app);
    if (!file.is_open()) return;

    auto now = std::chrono::system_clock::now();
    auto tm_now = std::chrono::system_clock::to_time_t(now);
    tm local;
    localtime_s(&local, &tm_now);

    const wchar_t* level_str = L"INFO";
    if (lvl == AntLogLevel::Debug) level_str = L"DEBUG";
    if (lvl == AntLogLevel::Error) level_str = L"ERR";

    file << std::put_time(&local, L"[%Y-%m-%d %H:%M:%S] ")
        << L"[" << level_str << L"] [PID:" << GetCurrentProcessId() << L"] "
        << msg << std::endl;
}

void AntLogger::Info(const std::wstring& msg) { Write(AntLogLevel::Info, msg); }
void AntLogger::Error(const std::wstring& msg) { Write(AntLogLevel::Error, msg); }
void AntLogger::Debug(const std::wstring& msg) { Write(AntLogLevel::Debug, msg); }
#pragma once
#include <string>

enum class AntLogLevel { Debug, Info, Error };

class AntLogger {
public:
    static void Info(const std::wstring& msg);
    static void Error(const std::wstring& msg);
    static void Debug(const std::wstring& msg);
private:
    static void Write(AntLogLevel lvl, const std::wstring& msg);
};
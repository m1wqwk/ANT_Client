#pragma once
#include <string>
#include <windows.h>
#include <mutex>

class AuthManager {
public:
    static AuthManager& GetInstance();

    bool Login(const std::wstring& username, const std::wstring& password);
    void Logout();
    bool IsAuthenticated();
    std::wstring GetUsername();
    std::wstring GetAccessToken();

private:
    AuthManager();
    ~AuthManager();

    std::mutex mtx;
    std::wstring currentUsername;
    std::wstring accessToken;
    std::wstring refreshToken;

    HANDLE hRefreshThread;
    HANDLE hStopEvent;

    static DWORD WINAPI RefreshThreadProc(LPVOID lpParam);
    void RunRefreshLoop();
    void PerformTokenRefresh();
};
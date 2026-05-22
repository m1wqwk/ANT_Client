#include "auth_mgr.h"
#include "http_client.h"
#include "license_mgr.h"
#include "../common/logging.h"
#include "../common/config.h"

AuthManager& AuthManager::GetInstance() {
    static AuthManager instance;
    return instance;
}

AuthManager::AuthManager() : hRefreshThread(NULL) {
    hStopEvent = CreateEventW(NULL, TRUE, FALSE, NULL);
}

AuthManager::~AuthManager() {
    Logout();
    CloseHandle(hStopEvent);
}

bool AuthManager::Login(const std::wstring& username, const std::wstring& password) {
    HttpClient client(Config::API_HOST, Config::API_PORT);
    std::wstring jsonBody = L"{\"username\":\"" + username + L"\",\"password\":\"" + password + L"\"}";

    Log(LogLevel::Info, L"[AuthMgr] Attempting login for user: " + username);
    HttpResponse response = client.PostJson(L"/auth/login", jsonBody);

    if (response.statusCode == 200) {
        std::lock_guard<std::mutex> lock(mtx);
        currentUsername = username;
        accessToken = ExtractJsonValue(response.body, L"accessToken");
        refreshToken = ExtractJsonValue(response.body, L"refreshToken");

        Log(LogLevel::Info, L"[AuthMgr] Login successful. Tokens saved.");

        if (!hRefreshThread) {
            ResetEvent(hStopEvent);
            hRefreshThread = CreateThread(NULL, 0, RefreshThreadProc, this, 0, NULL);
        }

        CreateThread(NULL, 0, [](LPVOID) -> DWORD {
            LicenseManager::GetInstance().FetchLicenseStatus();
            return 0;
            }, NULL, 0, NULL);

        return true;
    }

    Log(LogLevel::Error, L"[AuthMgr] Login failed. HTTP " + std::to_wstring(response.statusCode));
    return false;
}

void AuthManager::Logout() {
    std::lock_guard<std::mutex> lock(mtx);

    SetEvent(hStopEvent);
    if (hRefreshThread) {
        WaitForSingleObject(hRefreshThread, 2000);
        CloseHandle(hRefreshThread);
        hRefreshThread = NULL;
    }

    currentUsername.clear();
    accessToken.clear();
    refreshToken.clear();

    Log(LogLevel::Info, L"[AuthMgr] Logged out. Tokens cleared.");
    LicenseManager::GetInstance().ClearLicense();
}

bool AuthManager::IsAuthenticated() {
    std::lock_guard<std::mutex> lock(mtx);
    return !accessToken.empty();
}

std::wstring AuthManager::GetUsername() {
    std::lock_guard<std::mutex> lock(mtx);
    return currentUsername;
}

std::wstring AuthManager::GetAccessToken() {
    std::lock_guard<std::mutex> lock(mtx);
    return accessToken;
}

DWORD WINAPI AuthManager::RefreshThreadProc(LPVOID lpParam) {
    AuthManager* mgr = reinterpret_cast<AuthManager*>(lpParam);
    mgr->RunRefreshLoop();
    return 0;
}

void AuthManager::RunRefreshLoop() {
    const DWORD REFRESH_INTERVAL_MS = 60 * 1000; // 1 минута

    while (WaitForSingleObject(hStopEvent, REFRESH_INTERVAL_MS) == WAIT_TIMEOUT) {
        PerformTokenRefresh();
    }
}

void AuthManager::PerformTokenRefresh() {
    std::wstring refToken;
    {
        std::lock_guard<std::mutex> lock(mtx);
        refToken = refreshToken;
    }

    if (refToken.empty()) return;

    HttpClient client(Config::API_HOST, Config::API_PORT);
    std::wstring jsonBody = L"{\"refreshToken\":\"" + refToken + L"\"}";

    HttpResponse response = client.PostJson(L"/auth/refresh", jsonBody, accessToken);

    if (response.statusCode == 200) {
        std::lock_guard<std::mutex> lock(mtx);
        accessToken = ExtractJsonValue(response.body, L"accessToken");
        refreshToken = ExtractJsonValue(response.body, L"refreshToken");
        Log(LogLevel::Info, L"[AuthMgr] Tokens refreshed.");
    }
    else {
        Log(LogLevel::Error, L"[AuthMgr] Token refresh failed. Logging out...");
        Logout();
    }
}
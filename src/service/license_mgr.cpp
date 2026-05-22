#include "license_mgr.h"
#include "auth_mgr.h"
#include "http_client.h"
#include "../common/config.h"
#include "../common/logging.h"
#include <iphlpapi.h>

#pragma comment(lib, "iphlpapi.lib")

LicenseManager& LicenseManager::GetInstance() {
    static LicenseManager instance;
    return instance;
}

LicenseManager::LicenseManager() : hasActiveLicense(false), hRefreshThread(NULL) {
    hStopEvent = CreateEventW(NULL, TRUE, FALSE, NULL);
}

LicenseManager::~LicenseManager() {
    ClearLicense();
    CloseHandle(hStopEvent);
}

std::wstring LicenseManager::GetMacAddress() {
    ULONG outBufLen = 0;
    if (GetAdaptersInfo(NULL, &outBufLen) == ERROR_BUFFER_OVERFLOW) {
        PIP_ADAPTER_INFO pAdapterInfo = (IP_ADAPTER_INFO*)malloc(outBufLen);
        if (GetAdaptersInfo(pAdapterInfo, &outBufLen) == NO_ERROR) {
            char mac[18];
            sprintf_s(mac, "%02X-%02X-%02X-%02X-%02X-%02X",
                pAdapterInfo->Address[0], pAdapterInfo->Address[1], pAdapterInfo->Address[2],
                pAdapterInfo->Address[3], pAdapterInfo->Address[4], pAdapterInfo->Address[5]);
            free(pAdapterInfo);
            std::string s(mac);
            return std::wstring(s.begin(), s.end());
        }
        free(pAdapterInfo);
    }
    return L"00-00-00-00-00-00";
}

std::wstring LicenseManager::GetHostName() {
    wchar_t buffer[MAX_COMPUTERNAME_LENGTH + 1];
    DWORD size = sizeof(buffer) / sizeof(buffer[0]);
    if (GetComputerNameW(buffer, &size)) {
        return std::wstring(buffer);
    }
    return L"UnknownDevice";
}

bool LicenseManager::FetchLicenseStatus() {
    std::wstring token = AuthManager::GetInstance().GetAccessToken();
    if (token.empty()) return false;

    std::wstring codeToCheck;
    {
        std::lock_guard<std::mutex> lock(mtx);
        codeToCheck = currentLicenseCode;
    }

    if (codeToCheck.empty()) {
        Log(LogLevel::Info, L"[LicenseMgr] No license code to check.");
        return false;
    }

    HttpClient client(Config::API_HOST, Config::API_PORT);
    std::wstring jsonBody = L"{\"code\":\"" + codeToCheck + L"\",\"macAddress\":\"" + GetMacAddress() + L"\"}";
    HttpResponse response = client.PostJson(L"/api/client/licenses/check", jsonBody, token);

    if (response.statusCode == 200) {
        std::lock_guard<std::mutex> lock(mtx);
        hasActiveLicense = true;
        expirationDate = ExtractJsonValue(response.body, L"licenseExpirationDate");

        size_t dotPos = expirationDate.find(L'.');
        if (dotPos != std::wstring::npos) expirationDate = expirationDate.substr(0, dotPos);
        size_t tPos = expirationDate.find(L'T');
        if (tPos != std::wstring::npos) expirationDate[tPos] = L' ';

        productName = L"ANT Protection";

        if (!hRefreshThread) {
            ResetEvent(hStopEvent);
            hRefreshThread = CreateThread(NULL, 0, RefreshThreadProc, this, 0, NULL);
        }
        return true;
    }

    ClearLicense();
    return false;
}

bool LicenseManager::ActivateLicense(const std::wstring& key) {
    std::wstring token = AuthManager::GetInstance().GetAccessToken();
    if (token.empty()) return false;

    HttpClient client(Config::API_HOST, Config::API_PORT);
    std::wstring jsonBody = L"{\"code\":\"" + key + L"\",\"deviceName\":\"" + GetHostName() + L"\",\"macAddress\":\"" + GetMacAddress() + L"\"}";

    HttpResponse response = client.PostJson(L"/api/client/licenses/activate", jsonBody, token);

    if (response.statusCode == 200) {
        std::wstring parsedExpiration = ExtractJsonValue(response.body, L"licenseExpirationDate");

        if (!parsedExpiration.empty()) {
            std::lock_guard<std::mutex> lock(mtx);
            hasActiveLicense = true;
            currentLicenseCode = key;
            expirationDate = parsedExpiration;

            size_t dotPos = expirationDate.find(L'.');
            if (dotPos != std::wstring::npos) expirationDate = expirationDate.substr(0, dotPos);
            size_t tPos = expirationDate.find(L'T');
            if (tPos != std::wstring::npos) expirationDate[tPos] = L' ';

            productName = L"ANT Protection";

            if (!hRefreshThread) {
                ResetEvent(hStopEvent);
                hRefreshThread = CreateThread(NULL, 0, RefreshThreadProc, this, 0, NULL);
            }
            return true;
        }
        else {
            std::lock_guard<std::mutex> lock(mtx);
            currentLicenseCode = key;
            return FetchLicenseStatus();
        }
    }

    return FetchLicenseStatus();
}

void LicenseManager::ClearLicense() {
    std::lock_guard<std::mutex> lock(mtx);

    SetEvent(hStopEvent);
    if (hRefreshThread) {
        WaitForSingleObject(hRefreshThread, 1000);
        CloseHandle(hRefreshThread);
        hRefreshThread = NULL;
    }

    hasActiveLicense = false;
    currentLicenseCode.clear();
    expirationDate.clear();
    productName.clear();

    Log(LogLevel::Info, L"[LicenseMgr] License cleared.");
}

bool LicenseManager::HasLicense() {
    std::lock_guard<std::mutex> lock(mtx);
    return hasActiveLicense;
}

std::wstring LicenseManager::GetExpirationDate() {
    std::lock_guard<std::mutex> lock(mtx);
    return expirationDate;
}

std::wstring LicenseManager::GetProductName() {
    std::lock_guard<std::mutex> lock(mtx);
    return productName;
}

DWORD WINAPI LicenseManager::RefreshThreadProc(LPVOID lpParam) {
    LicenseManager* mgr = reinterpret_cast<LicenseManager*>(lpParam);
    mgr->RunRefreshLoop();
    return 0;
}

void LicenseManager::RunRefreshLoop() {
    const DWORD REFRESH_INTERVAL_MS = 120000; // 2 минуты

    while (WaitForSingleObject(hStopEvent, REFRESH_INTERVAL_MS) == WAIT_TIMEOUT) {
        FetchLicenseStatus();
    }
}
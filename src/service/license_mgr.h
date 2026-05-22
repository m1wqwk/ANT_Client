#pragma once
#include <string>
#include <windows.h>
#include <mutex>

class LicenseManager {
public:
    static LicenseManager& GetInstance();

    bool ActivateLicense(const std::wstring& key);
    bool FetchLicenseStatus();
    void ClearLicense();
    bool HasLicense();
    std::wstring GetExpirationDate();
    std::wstring GetProductName();

private:
    LicenseManager();
    ~LicenseManager();

    std::mutex mtx;
    bool hasActiveLicense;
    std::wstring expirationDate;
    std::wstring productName;
    std::wstring currentLicenseCode;

    HANDLE hRefreshThread;
    HANDLE hStopEvent;

    static DWORD WINAPI RefreshThreadProc(LPVOID lpParam);
    void RunRefreshLoop();
    std::wstring GetMacAddress();
    std::wstring GetHostName();
};
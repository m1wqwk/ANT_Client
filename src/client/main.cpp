#include <windows.h>
#include <winsvc.h>
#include <tlhelp32.h>
#include <shellapi.h>
#include <string>
#include "ui.h"
#include "rpc_client.h"
#include "../common/logging.h"

bool IsParentAntService() {
    DWORD currentPID = GetCurrentProcessId();
    DWORD parentPID = 0;

    HANDLE hSnapshot = CreateToolhelp32Snapshot(TH32CS_SNAPPROCESS, 0);
    if (hSnapshot == INVALID_HANDLE_VALUE) return false;

    PROCESSENTRY32W pe = { 0 };
    pe.dwSize = sizeof(PROCESSENTRY32W);

    if (Process32FirstW(hSnapshot, &pe)) {
        do {
            if (pe.th32ProcessID == currentPID) {
                parentPID = pe.th32ParentProcessID;
                break;
            }
        } while (Process32NextW(hSnapshot, &pe));
    }

    if (parentPID == 0) {
        CloseHandle(hSnapshot);
        return false;
    }

    bool isService = false;
    pe.dwSize = sizeof(PROCESSENTRY32W);

    if (Process32FirstW(hSnapshot, &pe)) {
        do {
            if (pe.th32ProcessID == parentPID) {
                std::wstring exeName = pe.szExeFile;
                for (auto& c : exeName) c = towlower(c);
                if (exeName == L"ant-service.exe") {
                    isService = true;
                    Log(LogLevel::Info, L"[Client] Parent verified: " + exeName);
                }
                else {
                    Log(LogLevel::Error, L"[Client] Invalid parent: " + exeName);
                }
                break;
            }
        } while (Process32NextW(hSnapshot, &pe));
    }

    CloseHandle(hSnapshot);
    return isService;
}

void CheckAndStartServiceIfNeeded() {
    SC_HANDLE hSCM = OpenSCManagerW(NULL, NULL, SC_MANAGER_CONNECT);
    if (!hSCM) return;

    SC_HANDLE hService = OpenServiceW(hSCM, L"ant-service", SERVICE_QUERY_STATUS);
    if (!hService) {
        CloseServiceHandle(hSCM);
        return;
    }

    SERVICE_STATUS_PROCESS ssp;
    DWORD bytesNeeded;

    if (QueryServiceStatusEx(hService, SC_STATUS_PROCESS_INFO, (LPBYTE)&ssp, sizeof(ssp), &bytesNeeded)) {
        if (ssp.dwCurrentState == SERVICE_STOPPED) {
            Log(LogLevel::Info, L"[Client] Service is stopped. Elevating to start it...");

            wchar_t exePath[MAX_PATH];
            GetModuleFileNameW(NULL, exePath, MAX_PATH);

            SHELLEXECUTEINFOW sei = { sizeof(sei) };
            sei.fMask = SEE_MASK_NOCLOSEPROCESS;
            sei.lpVerb = L"runas";
            sei.lpFile = exePath;
            sei.lpParameters = L"--start-service";
            sei.nShow = SW_HIDE;

            if (ShellExecuteExW(&sei)) {
                WaitForSingleObject(sei.hProcess, INFINITE);
                CloseHandle(sei.hProcess);

                Log(LogLevel::Info, L"[Client] Waiting for SERVICE_RUNNING...");
                while (ssp.dwCurrentState != SERVICE_RUNNING) {
                    Sleep(500);
                    QueryServiceStatusEx(hService, SC_STATUS_PROCESS_INFO, (LPBYTE)&ssp, sizeof(ssp), &bytesNeeded);
                }
                Log(LogLevel::Info, L"[Client] Service is now running.");
            }
            else {
                Log(LogLevel::Error, L"[Client] UAC prompt rejected.");
            }
        }
    }

    CloseServiceHandle(hService);
    CloseServiceHandle(hSCM);
}

int WINAPI wWinMain(HINSTANCE hInstance, HINSTANCE hPrevInstance, PWSTR pCmdLine, int nCmdShow) {
    UNREFERENCED_PARAMETER(hPrevInstance);
    std::wstring cmdLine(pCmdLine);

    if (cmdLine.find(L"--start-service") != std::wstring::npos) {
        SC_HANDLE hSCM = OpenSCManagerW(NULL, NULL, SC_MANAGER_CONNECT);
        if (hSCM) {
            SC_HANDLE hService = OpenServiceW(hSCM, L"ant-service", SERVICE_START);
            if (hService) {
                StartServiceW(hService, 0, NULL);
                CloseServiceHandle(hService);
            }
            CloseServiceHandle(hSCM);
        }
        return 0;
    }

    if (cmdLine.find(L"--stop-service") != std::wstring::npos) {
        Log(LogLevel::Info, L"[Client] Sending stop command via RPC...");
        long status = SendServiceStopCommand();
        if (status == 0) {
            Log(LogLevel::Info, L"[Client] Stop command accepted.");
        }
        else if (status == 5) {
            Log(LogLevel::Error, L"[Client] Access Denied.");
        }
        else {
            Log(LogLevel::Error, L"[Client] Failed to connect to service.");
        }
        return 0;
    }

    Log(LogLevel::Info, L"[Client] Starting initialization...");

    CheckAndStartServiceIfNeeded();

    if (!IsParentAntService()) {
        Log(LogLevel::Info, L"[Client] Not launched by service. Requesting launch from service...");
        DWORD sessionId;
        ProcessIdToSessionId(GetCurrentProcessId(), &sessionId);
        bool runHidden = (cmdLine.find(L"--hidden") != std::wstring::npos);
        SendLaunchRequestToService(sessionId, runHidden);
        return 0;
    }

    HANDLE hMutex = CreateMutexW(NULL, TRUE, L"Local\\ANT_CLIENT_UNIQUE_MUTEX");
    if (GetLastError() == ERROR_ALREADY_EXISTS) {
        if (hMutex) CloseHandle(hMutex);
        Log(LogLevel::Info, L"[Client] Another instance already running.");
        return 0;
    }

    bool runHidden = (cmdLine.find(L"--hidden") != std::wstring::npos);
    int exitCode = RunUI(hInstance, nCmdShow, runHidden);

    ReleaseMutex(hMutex);
    CloseHandle(hMutex);
    return exitCode;
}
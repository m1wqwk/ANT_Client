#include <windows.h>
#include <winsvc.h>
#include <tlhelp32.h>
#include <string>
#include <fstream>
#include <chrono>
#include <ctime>
#include <iomanip>

std::wstring GetExeDirectory() {
    wchar_t path[MAX_PATH];
    GetModuleFileNameW(NULL, path, MAX_PATH);
    std::wstring exePath(path);
    size_t pos = exePath.find_last_of(L"\\/");
    if (pos != std::wstring::npos) {
        return exePath.substr(0, pos + 1);
    }
    return L"";
}

void LogToFile(const std::wstring& msg) {
    std::wofstream log(L"ant_client.log", std::ios::app);
    if (log.is_open()) {
        SYSTEMTIME st;
        GetLocalTime(&st);
        log << L"[" << st.wHour << L":" << st.wMinute << L":" << st.wSecond << L"] " << msg << std::endl;
    }
}

bool CheckAndStartServiceIfNeeded() {
    SC_HANDLE scm = OpenSCManagerW(NULL, NULL, SC_MANAGER_CONNECT);
    if (!scm) return false;

    SC_HANDLE svc = OpenServiceW(scm, L"AntService", SERVICE_QUERY_STATUS);
    if (!svc) {
        CloseServiceHandle(scm);
        return false;
    }

    SERVICE_STATUS ss;
    bool serviceWasStopped = false;

    if (QueryServiceStatus(svc, &ss) && ss.dwCurrentState == SERVICE_STOPPED) {
        LogToFile(L"Service is stopped. Requesting start via UAC...");
        serviceWasStopped = true;

        std::wstring exeDir = GetExeDirectory();
        std::wstring servicePath = exeDir + L"ant-service.exe";

        SHELLEXECUTEINFOW sei = { sizeof(sei) };
        sei.fMask = SEE_MASK_NOCLOSEPROCESS;
        sei.lpVerb = L"runas";
        sei.lpFile = servicePath.c_str();
        sei.lpParameters = L"--install-and-start";
        sei.nShow = SW_HIDE;

        if (ShellExecuteExW(&sei)) {
            LogToFile(L"UAC accepted, waiting for service to start...");
            WaitForSingleObject(sei.hProcess, INFINITE);
            CloseHandle(sei.hProcess);

            for (int i = 0; i < 30; i++) {
                Sleep(1000);
                if (QueryServiceStatus(svc, &ss) && ss.dwCurrentState == SERVICE_RUNNING) {
                    LogToFile(L"Service is now running");
                    break;
                }
            }
        }
        else {
            LogToFile(L"UAC rejected or failed");
        }
    }

    CloseServiceHandle(svc);
    CloseServiceHandle(scm);
    return serviceWasStopped;
}

bool IsParentAntService() {
    DWORD pid = GetCurrentProcessId();
    DWORD parentPid = 0;

    HANDLE snapshot = CreateToolhelp32Snapshot(TH32CS_SNAPPROCESS, 0);
    if (snapshot == INVALID_HANDLE_VALUE) return false;

    PROCESSENTRY32W pe = { sizeof(pe) };
    if (Process32FirstW(snapshot, &pe)) {
        do {
            if (pe.th32ProcessID == pid) {
                parentPid = pe.th32ParentProcessID;
                break;
            }
        } while (Process32NextW(snapshot, &pe));
    }
    CloseHandle(snapshot);

    if (parentPid == 0) return false;

    HANDLE hParent = OpenProcess(PROCESS_QUERY_INFORMATION, FALSE, parentPid);
    if (!hParent) return false;

    wchar_t name[MAX_PATH];
    GetModuleBaseNameW(hParent, NULL, name, MAX_PATH);
    CloseHandle(hParent);

    std::wstring parentName(name);
    for (auto& c : parentName) c = towlower(c);

    return (parentName == L"ant-service.exe");
}

void StopService() {
    std::wstring exeDir = GetExeDirectory();
    std::wstring clientPath = exeDir + L"ant-client.exe";

    SHELLEXECUTEINFOW sei = { sizeof(sei) };
    sei.fMask = SEE_MASK_NOCLOSEPROCESS;
    sei.lpVerb = L"runas";
    sei.lpFile = clientPath.c_str();
    sei.lpParameters = L"--stop-service-force";
    sei.nShow = SW_HIDE;

    ShellExecuteExW(&sei);
}

int RunUI(HINSTANCE hInstance, int nCmdShow, bool runHidden);

int WINAPI wWinMain(HINSTANCE hInstance, HINSTANCE hPrevInstance, PWSTR pCmdLine, int nCmdShow) {
    UNREFERENCED_PARAMETER(hPrevInstance);

    LogToFile(L"=== Client started ===");
    std::wstring cmdLine(pCmdLine);

    if (cmdLine.find(L"--install-and-start") != std::wstring::npos) {
        LogToFile(L"Elevated mode: installing/starting service...");
        std::wstring exeDir = GetExeDirectory();
        std::wstring servicePath = exeDir + L"ant-service.exe";

        STARTUPINFOW si = { sizeof(si) };
        PROCESS_INFORMATION pi = {};

        std::wstring installCmd = L"\"" + servicePath + L"\" --install";
        CreateProcessW(NULL, (LPWSTR)installCmd.c_str(), NULL, NULL, FALSE, 0, NULL, NULL, &si, &pi);
        WaitForSingleObject(pi.hProcess, 5000);
        CloseHandle(pi.hProcess);
        CloseHandle(pi.hThread);

        SC_HANDLE scm = OpenSCManagerW(NULL, NULL, SC_MANAGER_CONNECT);
        if (scm) {
            SC_HANDLE svc = OpenServiceW(scm, L"AntService", SERVICE_START);
            if (svc) {
                StartServiceW(svc, 0, NULL);
                CloseServiceHandle(svc);
            }
            CloseServiceHandle(scm);
        }
        return 0;
    }

    if (cmdLine.find(L"--stop-service-force") != std::wstring::npos) {
        LogToFile(L"Elevated mode: stopping service...");
        SC_HANDLE scm = OpenSCManagerW(NULL, NULL, SC_MANAGER_ALL_ACCESS);
        if (scm) {
            SC_HANDLE svc = OpenServiceW(scm, L"AntService", SERVICE_STOP);
            if (svc) {
                SERVICE_STATUS ss;
                ControlService(svc, SERVICE_CONTROL_STOP, &ss);
                CloseServiceHandle(svc);
            }
            CloseServiceHandle(scm);
        }
        return 0;
    }

    if (cmdLine.find(L"--stop-service") != std::wstring::npos) {
        LogToFile(L"Stop service command received, elevating...");
        StopService();
        return 0;
    }

    if (CheckAndStartServiceIfNeeded()) {
        LogToFile(L"Service was started by this client, exiting...");
        return 0;
    }

    if (!IsParentAntService()) {
        LogToFile(L"ERROR: Not launched by service! Parent is not ant-service.exe");
        MessageBoxW(NULL, L"This application must be launched by ANT Service!",
            L"Error", MB_OK | MB_ICONERROR);
        return 1;
    }

    LogToFile(L"Parent verification passed, starting UI...");

    HANDLE mutex = CreateMutexW(NULL, TRUE, L"Global\\ANT_Client_Mutex");
    if (GetLastError() == ERROR_ALREADY_EXISTS) {
        LogToFile(L"Another instance already running");
        CloseHandle(mutex);
        return 0;
    }

    bool runHidden = (cmdLine.find(L"--hidden") != std::wstring::npos);
    int result = RunUI(hInstance, nCmdShow, runHidden);

    ReleaseMutex(mutex);
    CloseHandle(mutex);

    LogToFile(L"=== Client finished ===");
    return result;
}
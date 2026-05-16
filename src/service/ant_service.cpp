#include <windows.h>
#include <winsvc.h>
#include <wtsapi32.h>
#include <userenv.h>
#include <string>
#include <fstream>
#include <chrono>
#include <iomanip>
#include <ctime>
#include <map>
#include <mutex>
#include <vector>

#pragma comment(lib, "wtsapi32.lib")
#pragma comment(lib, "userenv.lib")

std::wofstream g_logFile;
std::mutex g_logMutex;
SERVICE_STATUS_HANDLE g_statusHandle = NULL;
HANDLE g_stopEvent = NULL;
HANDLE g_jobObject = NULL;
std::map<DWORD, HANDLE> g_clientProcesses;
std::mutex g_procMutex;

void LogToFile(const std::wstring& msg) {
    std::lock_guard<std::mutex> lock(g_logMutex);

    static bool fileOpened = false;
    if (!fileOpened) {
        g_logFile.open(L"C:\\Windows\\Temp\\ant_service.log", std::ios::app);
        fileOpened = true;
    }

    if (g_logFile.is_open()) {
        SYSTEMTIME st;
        GetLocalTime(&st);

        g_logFile << L"["
            << std::setw(4) << st.wYear << L"-"
            << std::setw(2) << st.wMonth << L"-"
            << std::setw(2) << st.wDay << L" "
            << std::setw(2) << st.wHour << L":"
            << std::setw(2) << st.wMinute << L":"
            << std::setw(2) << st.wSecond << L"] "
            << msg << std::endl;
        g_logFile.flush();
    }
}

DWORD LaunchClientInSession(DWORD sessionId, bool hidden = true) {
    if (sessionId == 0) return 0;

    HANDLE userToken = NULL;
    if (!WTSQueryUserToken(sessionId, &userToken)) {
        LogToFile(L"Failed to get token for session " + std::to_wstring(sessionId));
        return 0;
    }

    HANDLE primaryToken = NULL;
    if (!DuplicateTokenEx(userToken, TOKEN_ALL_ACCESS, NULL, SecurityImpersonation, TokenPrimary, &primaryToken)) {
        LogToFile(L"DuplicateTokenEx failed");
        CloseHandle(userToken);
        return 0;
    }
    CloseHandle(userToken);

    wchar_t servicePath[MAX_PATH];
    GetModuleFileNameW(NULL, servicePath, MAX_PATH);
    std::wstring servicePathStr(servicePath);

    size_t lastSlash = servicePathStr.find_last_of(L"\\/");
    std::wstring clientPath;
    if (lastSlash != std::wstring::npos) {
        clientPath = servicePathStr.substr(0, lastSlash + 1) + L"ant-client.exe";
    }
    else {
        clientPath = L"ant-client.exe";
    }

    std::wstring cmdLine = L"\"" + clientPath + L"\"";
    if (hidden) {
        cmdLine += L" --hidden";
    }

    LogToFile(L"Launching: " + cmdLine);

    STARTUPINFOW si = { 0 };
    si.cb = sizeof(STARTUPINFOW);
    si.lpDesktop = (LPWSTR)L"winsta0\\default";
    si.dwFlags = STARTF_USESHOWWINDOW;
    si.wShowWindow = hidden ? SW_HIDE : SW_SHOW;

    PROCESS_INFORMATION pi = { 0 };

    LPVOID envBlock = NULL;
    CreateEnvironmentBlock(&envBlock, primaryToken, FALSE);

    BOOL success = CreateProcessAsUserW(
        primaryToken,
        clientPath.c_str(),
        (LPWSTR)cmdLine.c_str(),
        NULL, NULL, FALSE,
        CREATE_UNICODE_ENVIRONMENT,
        envBlock, NULL, &si, &pi
    );

    if (envBlock) {
        DestroyEnvironmentBlock(envBlock);
    }

    if (success) {
        LogToFile(L"Launched client PID=" + std::to_wstring(pi.dwProcessId) + L" in session " + std::to_wstring(sessionId));

        if (g_jobObject) {
            AssignProcessToJobObject(g_jobObject, pi.hProcess);
        }

        {
            std::lock_guard<std::mutex> lock(g_procMutex);
            auto it = g_clientProcesses.find(sessionId);
            if (it != g_clientProcesses.end() && it->second) {
                CloseHandle(it->second);
            }
            g_clientProcesses[sessionId] = pi.hProcess;
        }

        ResumeThread(pi.hThread);
        CloseHandle(pi.hThread);
        return pi.dwProcessId;
    }

    LogToFile(L"CreateProcessAsUser failed: " + std::to_wstring(GetLastError()));
    CloseHandle(primaryToken);
    return 0;
}

void LaunchInAllSessions() {
    PWTS_SESSION_INFO sessions = NULL;
    DWORD count = 0;

    if (WTSEnumerateSessionsW(WTS_CURRENT_SERVER_HANDLE, 0, 1, &sessions, &count)) {
        for (DWORD i = 0; i < count; i++) {
            if (sessions[i].SessionId != 0) {
                LaunchClientInSession(sessions[i].SessionId);
            }
        }
        WTSFreeMemory(sessions);
    }
    else {
        LogToFile(L"WTSEnumerateSessions failed: " + std::to_wstring(GetLastError()));
    }
}

void TerminateAllClients() {
    std::lock_guard<std::mutex> lock(g_procMutex);
    for (auto& pair : g_clientProcesses) {
        if (pair.second) {
            LogToFile(L"Terminating client in session " + std::to_wstring(pair.first));
            TerminateProcess(pair.second, 0);
            CloseHandle(pair.second);
        }
    }
    g_clientProcesses.clear();
}

DWORD WINAPI ServiceCtrlHandler(DWORD ctrl, DWORD eventType, LPVOID data, LPVOID ctx) {
    switch (ctrl) {
    case SERVICE_CONTROL_STOP:
    case SERVICE_CONTROL_SHUTDOWN:
        LogToFile(L"Ignoring stop/shutdown signal (requirement #3)");
        return NO_ERROR;

    case SERVICE_CONTROL_SESSIONCHANGE:
        if (eventType == WTS_SESSION_LOGON) {
            PWTSSESSION_NOTIFICATION pn = (PWTSSESSION_NOTIFICATION)data;
            if (pn && pn->dwSessionId != 0) {
                LogToFile(L"User logged in session " + std::to_wstring(pn->dwSessionId));
                LaunchClientInSession(pn->dwSessionId);
            }
        }
        return NO_ERROR;
    }
    return NO_ERROR;
}

void WINAPI ServiceMain(DWORD argc, LPWSTR* argv) {
    LogToFile(L"=== Service starting ===");

    g_statusHandle = RegisterServiceCtrlHandlerExW(L"AntService", ServiceCtrlHandler, NULL);
    if (!g_statusHandle) {
        LogToFile(L"Failed to register handler: " + std::to_wstring(GetLastError()));
        return;
    }

    SERVICE_STATUS ss = { 0 };
    ss.dwServiceType = SERVICE_WIN32_OWN_PROCESS;
    ss.dwCurrentState = SERVICE_RUNNING;
    ss.dwControlsAccepted = SERVICE_ACCEPT_SESSIONCHANGE;
    ss.dwWin32ExitCode = NO_ERROR;
    ss.dwCheckPoint = 0;
    ss.dwWaitHint = 0;

    if (!SetServiceStatus(g_statusHandle, &ss)) {
        LogToFile(L"Failed to set service status: " + std::to_wstring(GetLastError()));
        return;
    }

    LogToFile(L"Service registered successfully");

    g_jobObject = CreateJobObjectW(NULL, NULL);
    if (g_jobObject) {
        JOBOBJECT_EXTENDED_LIMIT_INFORMATION jeli = { 0 };
        jeli.BasicLimitInformation.LimitFlags = JOB_OBJECT_LIMIT_KILL_ON_JOB_CLOSE;
        if (!SetInformationJobObject(g_jobObject, JobObjectExtendedLimitInformation, &jeli, sizeof(jeli))) {
            LogToFile(L"Failed to set job object limits: " + std::to_wstring(GetLastError()));
        }
        LogToFile(L"Job object created successfully");
    }

    g_stopEvent = CreateEventW(NULL, TRUE, FALSE, NULL);

    LogToFile(L"Launching clients in active sessions...");
    LaunchInAllSessions();

    LogToFile(L"Service is running. Waiting for stop signal...");
    WaitForSingleObject(g_stopEvent, INFINITE);

    LogToFile(L"Stop signal received. Terminating all clients...");
    TerminateAllClients();

    if (g_jobObject) {
        CloseHandle(g_jobObject);
        g_jobObject = NULL;
    }
    if (g_stopEvent) {
        CloseHandle(g_stopEvent);
        g_stopEvent = NULL;
    }

    ss.dwCurrentState = SERVICE_STOPPED;
    SetServiceStatus(g_statusHandle, &ss);

    LogToFile(L"=== Service stopped ===");

    if (g_logFile.is_open()) {
        g_logFile.close();
    }
}

void InstallService() {
    SC_HANDLE scm = OpenSCManagerW(NULL, NULL, SC_MANAGER_CREATE_SERVICE);
    if (!scm) {
        LogToFile(L"Failed to open SCM. Run as Administrator! Error: " + std::to_wstring(GetLastError()));
        return;
    }

    wchar_t path[MAX_PATH];
    GetModuleFileNameW(NULL, path, MAX_PATH);

    SC_HANDLE svc = CreateServiceW(
        scm,
        L"AntService",
        L"ANT Client Service",
        SERVICE_ALL_ACCESS,
        SERVICE_WIN32_OWN_PROCESS,
        SERVICE_AUTO_START,
        SERVICE_ERROR_NORMAL,
        path,
        NULL, NULL, NULL, NULL, NULL
    );

    if (svc) {
        LogToFile(L"Service installed successfully");
        CloseServiceHandle(svc);
    }
    else {
        DWORD err = GetLastError();
        if (err == ERROR_SERVICE_EXISTS) {
            LogToFile(L"Service already exists");
        }
        else {
            LogToFile(L"Failed to install service. Error: " + std::to_wstring(err));
        }
    }

    CloseServiceHandle(scm);
}

int wmain(int argc, wchar_t* argv[]) {
    if (argc > 1) {
        if (wcscmp(argv[1], L"--install") == 0) {
            InstallService();
            return 0;
        }
        if (wcscmp(argv[1], L"--stop") == 0) {
            if (g_stopEvent) {
                SetEvent(g_stopEvent);
            }
            return 0;
        }
    }

    SERVICE_TABLE_ENTRYW table[] = {
        { (LPWSTR)L"AntService", ServiceMain },
        { NULL, NULL }
    };

    if (!StartServiceCtrlDispatcherW(table)) {
        DWORD err = GetLastError();
        if (err == ERROR_FAILED_SERVICE_CONTROLLER_CONNECT) {
            LogToFile(L"Cannot run as service directly. Use: " + std::wstring(argv[0]) + L" --install");
            MessageBoxW(NULL, L"This program must be run as a Windows Service.\nUse --install from Administrator Command Prompt.",
                L"ANT Service", MB_OK | MB_ICONINFORMATION);
        }
        else {
            LogToFile(L"StartServiceCtrlDispatcher failed: " + std::to_wstring(err));
        }
        return 1;
    }

    return 0;
}
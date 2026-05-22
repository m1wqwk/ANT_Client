#include <windows.h>
#include <winsvc.h>
#include <wtsapi32.h>
#include <string>
#include "process_mgr.h"
#include "rpc_server.h"
#include "../common/logging.h"

SERVICE_STATUS g_ServiceStatus = { 0 };
SERVICE_STATUS_HANDLE g_StatusHandle = NULL;
HANDLE g_hStopEvent = NULL;

DWORD WINAPI ServiceCtrlHandlerEx(DWORD dwControl, DWORD dwEventType, LPVOID lpEventData, LPVOID lpContext) {
    UNREFERENCED_PARAMETER(lpContext);

    switch (dwControl) {
    case SERVICE_CONTROL_SESSIONCHANGE:
        if (dwEventType == WTS_SESSION_LOGON) {
            PWTSSESSION_NOTIFICATION pNotification = (PWTSSESSION_NOTIFICATION)lpEventData;
            Log(LogLevel::Info, L"[Service] User logon in session: " + std::to_wstring(pNotification->dwSessionId));
            LaunchClientInSession(pNotification->dwSessionId, true);
        }
        return NO_ERROR;
    }

    return ERROR_CALL_NOT_IMPLEMENTED;
}

void WINAPI ServiceMain(DWORD argc, LPTSTR* argv) {
    UNREFERENCED_PARAMETER(argc);
    UNREFERENCED_PARAMETER(argv);

    Log(LogLevel::Info, L"[Service] ServiceMain called. Initializing...");

    g_StatusHandle = RegisterServiceCtrlHandlerExW(L"ant-service", ServiceCtrlHandlerEx, NULL);
    if (!g_StatusHandle) return;

    g_ServiceStatus.dwServiceType = SERVICE_WIN32_OWN_PROCESS;
    g_ServiceStatus.dwCurrentState = SERVICE_RUNNING;
    g_ServiceStatus.dwControlsAccepted = SERVICE_ACCEPT_SESSIONCHANGE;
    SetServiceStatus(g_StatusHandle, &g_ServiceStatus);

    g_hStopEvent = CreateEvent(NULL, TRUE, FALSE, NULL);

    if (InitProcessManager() && StartRpcServer()) {
        Log(LogLevel::Info, L"[Service] RPC server started. Launching clients...");
        LaunchInAllActiveSessions();
        WaitForSingleObject(g_hStopEvent, INFINITE);
        Log(LogLevel::Info, L"[Service] Stop event received. Shutting down...");
    }
    else {
        Log(LogLevel::Error, L"[Service] Failed to initialize.");
    }

    g_ServiceStatus.dwCurrentState = SERVICE_STOP_PENDING;
    SetServiceStatus(g_StatusHandle, &g_ServiceStatus);

    StopRpcServer();
    CleanupProcessManager();

    if (g_hStopEvent) CloseHandle(g_hStopEvent);

    g_ServiceStatus.dwCurrentState = SERVICE_STOPPED;
    SetServiceStatus(g_StatusHandle, &g_ServiceStatus);

    Log(LogLevel::Info, L"[Service] Service stopped.");
}

int wmain(int argc, wchar_t* argv[]) {
    if (argc > 1 && wcscmp(argv[1], L"--install") == 0) {
        Log(LogLevel::Info, L"[Installer] Installing service...");

        SC_HANDLE hSCM = OpenSCManager(NULL, NULL, SC_MANAGER_CREATE_SERVICE);
        if (!hSCM) {
            Log(LogLevel::Error, L"[Installer] Failed to open SCM. Run as Administrator!");
            return 1;
        }

        wchar_t exePath[MAX_PATH];
        GetModuleFileNameW(NULL, exePath, MAX_PATH);

        SC_HANDLE hService = CreateServiceW(hSCM, L"ant-service", L"ANT Client Service",
            SERVICE_ALL_ACCESS, SERVICE_WIN32_OWN_PROCESS, SERVICE_AUTO_START,
            SERVICE_ERROR_NORMAL, exePath, NULL, NULL, NULL, NULL, NULL);

        if (hService) {
            Log(LogLevel::Info, L"[Installer] Service installed. Starting...");
            StartServiceW(hService, 0, NULL);
            CloseServiceHandle(hService);
        }
        else {
            DWORD err = GetLastError();
            if (err == ERROR_SERVICE_EXISTS) {
                Log(LogLevel::Info, L"[Installer] Service already exists.");
            }
            else {
                Log(LogLevel::Error, L"[Installer] Failed to create service. Error: " + std::to_wstring(err));
            }
        }

        CloseServiceHandle(hSCM);
        return 0;
    }

    SERVICE_TABLE_ENTRYW ServiceTable[] = {
        { (LPWSTR)L"ant-service", ServiceMain },
        { NULL, NULL }
    };

    StartServiceCtrlDispatcherW(ServiceTable);
    return 0;
}
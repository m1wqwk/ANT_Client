#include "rpc_server.h"
#include <windows.h>
#include "service_rpc.h"
#include "../common/logging.h"
#include "process_mgr.h"
#include "auth_mgr.h"
#include "license_mgr.h"

#pragma comment(lib, "Rpcrt4.lib")

extern HANDLE g_hStopEvent;

bool IsCallerAdmin() {
    bool isAdmin = false;

    if (RpcImpersonateClient(NULL) == RPC_S_OK) {
        HANDLE hToken = NULL;
        if (OpenThreadToken(GetCurrentThread(), TOKEN_QUERY, FALSE, &hToken)) {
            BYTE adminSid[SECURITY_MAX_SID_SIZE];
            DWORD cbSid = sizeof(adminSid);

            if (CreateWellKnownSid(WinBuiltinAdministratorsSid, NULL, adminSid, &cbSid)) {
                BOOL isMember = FALSE;
                if (CheckTokenMembership(hToken, adminSid, &isMember)) {
                    isAdmin = (isMember == TRUE);
                }
            }
            CloseHandle(hToken);
        }
        RpcRevertToSelf();
    }

    return isAdmin;
}

long RpcStopService(handle_t IDL_handle) {
    UNREFERENCED_PARAMETER(IDL_handle);

    if (IsCallerAdmin()) {
        Log(LogLevel::Info, L"[RPC] Stop command from Administrator. Stopping service...");
        if (g_hStopEvent) {
            SetEvent(g_hStopEvent);
        }
        return 0;
    }
    else {
        Log(LogLevel::Info, L"[RPC] Stop command rejected - not Administrator.");
        return 5;
    }
}

long RpcRequestClientLaunch(handle_t IDL_handle, unsigned long sessionId, boolean hidden) {
    UNREFERENCED_PARAMETER(IDL_handle);
    LaunchClientInSession(sessionId, hidden == TRUE);
    return 0;
}

long RpcLogin(handle_t IDL_handle, const wchar_t* username, const wchar_t* password) {
    UNREFERENCED_PARAMETER(IDL_handle);
    Log(LogLevel::Info, L"[RPC] Login request for user: " + std::wstring(username));

    bool success = AuthManager::GetInstance().Login(username, password);
    return success ? 0 : 1;
}

long RpcLogout(handle_t IDL_handle) {
    UNREFERENCED_PARAMETER(IDL_handle);
    Log(LogLevel::Info, L"[RPC] Logout request");

    AuthManager::GetInstance().Logout();
    return 0;
}

long RpcGetAuthStatus(handle_t IDL_handle, wchar_t** username) {
    UNREFERENCED_PARAMETER(IDL_handle);

    if (AuthManager::GetInstance().IsAuthenticated()) {
        std::wstring uname = AuthManager::GetInstance().GetUsername();
        *username = (wchar_t*)midl_user_allocate((uname.length() + 1) * sizeof(wchar_t));
        wcscpy_s(*username, uname.length() + 1, uname.c_str());
        Log(LogLevel::Info, L"[RPC] Auth status: authenticated as " + uname);
        return 0;
    }

    *username = NULL;
    Log(LogLevel::Info, L"[RPC] Auth status: not authenticated");
    return 1;
}

long RpcActivateLicense(handle_t IDL_handle, const wchar_t* key) {
    UNREFERENCED_PARAMETER(IDL_handle);
    Log(LogLevel::Info, L"[RPC] Activate license request for key: " + std::wstring(key));

    bool success = LicenseManager::GetInstance().ActivateLicense(key);
    return success ? 0 : 1;
}

long RpcGetLicenseStatus(handle_t IDL_handle, wchar_t** expirationDate, wchar_t** productName) {
    UNREFERENCED_PARAMETER(IDL_handle);

    if (LicenseManager::GetInstance().HasLicense()) {
        std::wstring exp = LicenseManager::GetInstance().GetExpirationDate();
        std::wstring prod = LicenseManager::GetInstance().GetProductName();

        *expirationDate = (wchar_t*)midl_user_allocate((exp.length() + 1) * sizeof(wchar_t));
        wcscpy_s(*expirationDate, exp.length() + 1, exp.c_str());

        *productName = (wchar_t*)midl_user_allocate((prod.length() + 1) * sizeof(wchar_t));
        wcscpy_s(*productName, prod.length() + 1, prod.c_str());

        Log(LogLevel::Info, L"[RPC] License status: active, expires: " + exp);
        return 0;
    }

    *expirationDate = NULL;
    *productName = NULL;
    Log(LogLevel::Info, L"[RPC] License status: no active license");
    return 1;
}

long RpcStartScan(handle_t IDL_handle, const wchar_t* path) {
    UNREFERENCED_PARAMETER(IDL_handle);
    Log(LogLevel::Info, L"[RPC] Start scan request for path: " + std::wstring(path));

    if (!LicenseManager::GetInstance().HasLicense()) {
        Log(LogLevel::Error, L"[RPC] Scan blocked - no active license");
        return 403;
    }

    Log(LogLevel::Info, L"[RPC] Scan started successfully");
    return 0;
}

bool StartRpcServer() {
    RPC_STATUS status;

    status = RpcServerUseProtseqEpW(
        (RPC_WSTR)L"ncalrpc",
        RPC_C_PROTSEQ_MAX_REQS_DEFAULT,
        (RPC_WSTR)L"ant_alpc_port",
        NULL
    );

    if (status != RPC_S_OK) {
        Log(LogLevel::Error, L"[RPC] RpcServerUseProtseqEpW failed: " + std::to_wstring(status));
        return false;
    }

    status = RpcServerRegisterIf(service_rpc_v1_0_s_ifspec, NULL, NULL);
    if (status != RPC_S_OK) {
        Log(LogLevel::Error, L"[RPC] RpcServerRegisterIf failed: " + std::to_wstring(status));
        return false;
    }

    status = RpcServerListen(1, RPC_C_LISTEN_MAX_CALLS_DEFAULT, TRUE);
    if (status != RPC_S_OK && status != RPC_S_ALREADY_LISTENING) {
        Log(LogLevel::Error, L"[RPC] RpcServerListen failed: " + std::to_wstring(status));
        return false;
    }

    Log(LogLevel::Info, L"[RPC] Server started successfully on ALPC port: ant_alpc_port");
    return true;
}

void StopRpcServer() {
    Log(LogLevel::Info, L"[RPC] Stopping server...");
    RpcMgmtStopServerListening(NULL);
    RpcServerUnregisterIf(NULL, NULL, FALSE);
}

void* __RPC_USER midl_user_allocate(size_t size) {
    return malloc(size);
}

void __RPC_USER midl_user_free(void* p) {
    free(p);
}
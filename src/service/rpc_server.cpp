#include "rpc_server.h"
#include <windows.h>
#include "service_rpc.h"
#include "../common/logging.h"
#include "process_mgr.h"

#pragma comment(lib, "Rpcrt4.lib")

extern HANDLE g_hStopEvent;

bool IsCallerAdmin() {
    bool isAdmin = false;
    if (RpcImpersonateClient(NULL) == RPC_S_OK) {
        HANDLE hToken = NULL;
        if (OpenThreadToken(GetCurrentThread(), TOKEN_QUERY, FALSE, &hToken)) {
            SID_IDENTIFIER_AUTHORITY ntAuthority = SECURITY_NT_AUTHORITY;
            PSID administratorsGroup = NULL;

            if (AllocateAndInitializeSid(&ntAuthority, 2,
                SECURITY_BUILTIN_DOMAIN_RID,
                DOMAIN_ALIAS_RID_ADMINS,
                0, 0, 0, 0, 0, 0,
                &administratorsGroup))
            {
                BOOL isMember = FALSE;
                if (CheckTokenMembership(hToken, administratorsGroup, &isMember) && isMember) {
                    isAdmin = true;
                }
                FreeSid(administratorsGroup);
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
        if (g_hStopEvent) SetEvent(g_hStopEvent);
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

bool StartRpcServer() {
    RPC_STATUS status;

    status = RpcServerUseProtseqEpW((RPC_WSTR)L"ncalrpc", RPC_C_PROTSEQ_MAX_REQS_DEFAULT, (RPC_WSTR)L"ant_alpc_port", NULL);
    if (status != RPC_S_OK) return false;

    status = RpcServerRegisterIf(service_rpc_v1_0_s_ifspec, NULL, NULL);
    if (status != RPC_S_OK) return false;

    status = RpcServerListen(1, RPC_C_LISTEN_MAX_CALLS_DEFAULT, TRUE);
    return (status == RPC_S_OK || status == RPC_S_ALREADY_LISTENING);
}

void StopRpcServer() {
    RpcMgmtStopServerListening(NULL);
    RpcServerUnregisterIf(NULL, NULL, FALSE);
}

void* __RPC_USER midl_user_allocate(size_t size) { return malloc(size); }
void __RPC_USER midl_user_free(void* p) { free(p); }
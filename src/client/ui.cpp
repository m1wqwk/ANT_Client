#include "ui.h"
#include "rpc_client.h"
#include "../common/resource.h"
#include "../common/logging.h"
#include <shellapi.h>
#include <windows.h>

static NOTIFYICONDATAW nid = { 0 };
static HWND hMainWnd = NULL;
static UINT uTaskbarRestartMsg = 0;

void AddTrayIcon(HWND hwnd) {
    memset(&nid, 0, sizeof(nid));
    nid.cbSize = sizeof(NOTIFYICONDATAW);
    nid.hWnd = hwnd;
    nid.uID = IDI_APP_ICON;
    nid.uFlags = NIF_ICON | NIF_MESSAGE | NIF_TIP;
    nid.uCallbackMessage = WM_TRAYICON;
    nid.hIcon = LoadIconW(GetModuleHandleW(NULL), MAKEINTRESOURCEW(IDI_APP_ICON));
    wcscpy_s(nid.szTip, L"ANT Client");
    Shell_NotifyIconW(NIM_ADD, &nid);
}

void ShowContextMenu(HWND hwnd) {
    POINT pt;
    GetCursorPos(&pt);
    HMENU hMenu = LoadMenuW(GetModuleHandleW(NULL), MAKEINTRESOURCEW(IDR_TRAY_MENU));
    if (hMenu) {
        HMENU hSubMenu = GetSubMenu(hMenu, 0);
        SetForegroundWindow(hwnd);
        TrackPopupMenu(hSubMenu, TPM_BOTTOMALIGN | TPM_LEFTALIGN, pt.x, pt.y, 0, hwnd, NULL);
        DestroyMenu(hMenu);
    }
}

LRESULT CALLBACK WindowProc(HWND hwnd, UINT uMsg, WPARAM wParam, LPARAM lParam) {
    if (uMsg == uTaskbarRestartMsg) {
        AddTrayIcon(hwnd);
        return 0;
    }

    switch (uMsg) {
    case WM_PAINT: {
        PAINTSTRUCT ps;
        HDC hdc = BeginPaint(hwnd, &ps);
        RECT rect;
        GetClientRect(hwnd, &rect);

        HFONT hFont = CreateFontW(28, 0, 0, 0, FW_SEMIBOLD, FALSE, FALSE, FALSE,
            DEFAULT_CHARSET, OUT_DEFAULT_PRECIS, CLIP_DEFAULT_PRECIS,
            DEFAULT_QUALITY, DEFAULT_PITCH | FF_DONTCARE, L"Segoe UI");

        SelectObject(hdc, hFont);
        SetBkMode(hdc, TRANSPARENT);
        SetTextColor(hdc, RGB(0, 51, 102));
        DrawTextW(hdc, L"ANT Antivirus Client", -1, &rect, DT_CENTER | DT_VCENTER | DT_SINGLELINE);

        DeleteObject(hFont);
        EndPaint(hwnd, &ps);
        return 0;
    }

    case WM_TRAYICON:
        if (lParam == WM_LBUTTONUP) {
            ShowWindow(hwnd, SW_SHOW);
            SetForegroundWindow(hwnd);
        }
        else if (lParam == WM_RBUTTONUP) {
            ShowContextMenu(hwnd);
        }
        break;

    case WM_COMMAND:
        switch (LOWORD(wParam)) {
        case IDM_OPEN:
            ShowWindow(hwnd, SW_SHOW);
            SetForegroundWindow(hwnd);
            break;

        case IDM_EXIT:
        case IDM_FILE_EXIT: {
            long status = SendServiceStopCommand();

            if (status == 5) {
                Log(LogLevel::Info, L"[UI] Access Denied. Invoking UAC prompt...");
                wchar_t exePath[MAX_PATH];
                GetModuleFileNameW(NULL, exePath, MAX_PATH);

                SHELLEXECUTEINFOW sei = { sizeof(sei) };
                sei.fMask = SEE_MASK_NOCLOSEPROCESS;
                sei.hwnd = hwnd;
                sei.lpVerb = L"runas";
                sei.lpFile = exePath;
                sei.lpParameters = L"--stop-service";
                sei.nShow = SW_HIDE;

                if (ShellExecuteExW(&sei)) {
                    WaitForSingleObject(sei.hProcess, INFINITE);
                    DWORD exitCode = 0;
                    GetExitCodeProcess(sei.hProcess, &exitCode);
                    CloseHandle(sei.hProcess);
                    if (exitCode == 0) {
                        status = 0;
                    }
                }
                else {
                    DWORD err = GetLastError();
                    if (err != ERROR_CANCELLED) {
                        Log(LogLevel::Error, L"[UI] ShellExecuteEx failed. Error: " + std::to_wstring(err));
                    }
                    return 0;
                }
            }

            if (status == 0) {
                Log(LogLevel::Info, L"[UI] Service will terminate all clients.");
                DestroyWindow(hwnd);
            }
            else {
                Log(LogLevel::Error, L"[UI] Failed to communicate with Service.");
                DestroyWindow(hwnd);
            }
            break;
        }
        }
        break;

    case WM_CLOSE:
        ShowWindow(hwnd, SW_HIDE);
        return 0;

    case WM_DESTROY:
        Shell_NotifyIconW(NIM_DELETE, &nid);
        PostQuitMessage(0);
        return 0;
    }

    return DefWindowProcW(hwnd, uMsg, wParam, lParam);
}

int RunUI(HINSTANCE hInstance, int nCmdShow, bool runHidden) {
    uTaskbarRestartMsg = RegisterWindowMessageW(L"TaskbarCreated");

    const wchar_t CLASS_NAME[] = L"ANT_Client_MainWindowClass";

    WNDCLASSW wc = { 0 };
    wc.lpfnWndProc = WindowProc;
    wc.hInstance = hInstance;
    wc.lpszClassName = CLASS_NAME;
    wc.hIcon = LoadIconW(hInstance, MAKEINTRESOURCEW(IDI_APP_ICON));
    wc.hCursor = LoadCursorW(NULL, IDC_ARROW);
    wc.lpszMenuName = MAKEINTRESOURCEW(IDR_MAIN_MENU);
    wc.hbrBackground = (HBRUSH)(COLOR_WINDOW + 1);
    wc.style = CS_HREDRAW | CS_VREDRAW;

    if (!RegisterClassW(&wc)) return 0;

    hMainWnd = CreateWindowExW(
        0, CLASS_NAME, L"ANT Client",
        WS_OVERLAPPEDWINDOW,
        CW_USEDEFAULT, CW_USEDEFAULT, 500, 400,
        NULL, NULL, hInstance, NULL
    );

    if (!hMainWnd) return 0;

    AddTrayIcon(hMainWnd);

    if (runHidden) {
        ShowWindow(hMainWnd, SW_HIDE);
    }
    else {
        ShowWindow(hMainWnd, nCmdShow);
        SetForegroundWindow(hMainWnd);
        BringWindowToTop(hMainWnd);
    }

    UpdateWindow(hMainWnd);

    MSG msg = { 0 };
    while (GetMessageW(&msg, NULL, 0, 0)) {
        TranslateMessage(&msg);
        DispatchMessageW(&msg);
    }

    return (int)msg.wParam;
}
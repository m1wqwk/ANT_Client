#include <windows.h>
#include <shellapi.h>

NOTIFYICONDATAW nid = { 0 };
HWND mainHwnd = NULL;

LRESULT CALLBACK TrayWndProc(HWND hwnd, UINT msg, WPARAM wParam, LPARAM lParam) {
    switch (msg) {
    case WM_CREATE:
        memset(&nid, 0, sizeof(NOTIFYICONDATAW));
        nid.cbSize = sizeof(NOTIFYICONDATAW);
        nid.hWnd = hwnd;
        nid.uID = 1;
        nid.uFlags = NIF_ICON | NIF_MESSAGE | NIF_TIP;
        nid.uCallbackMessage = WM_USER + 100;
        nid.hIcon = LoadIconW(GetModuleHandleW(NULL), MAKEINTRESOURCEW(101));
        wcscpy_s(nid.szTip, L"ANT Client");
        Shell_NotifyIconW(NIM_ADD, &nid);
        break;

    case WM_USER + 100:
        if (lParam == WM_RBUTTONUP) {
            POINT pt;
            GetCursorPos(&pt);
            HMENU hMenu = CreatePopupMenu();
            AppendMenuW(hMenu, MF_STRING, 1, L"Открыть");
            AppendMenuW(hMenu, MF_STRING, 2, L"Выход");
            SetForegroundWindow(hwnd);
            TrackPopupMenu(hMenu, TPM_RIGHTBUTTON, pt.x, pt.y, 0, hwnd, NULL);
            DestroyMenu(hMenu);
        }
        break;

    case WM_COMMAND:
        if (LOWORD(wParam) == 1) {
            ShowWindow(hwnd, SW_SHOW);
        }
        else if (LOWORD(wParam) == 2) {
            Shell_NotifyIconW(NIM_DELETE, &nid);
            PostQuitMessage(0);
        }
        break;

    case WM_DESTROY:
        Shell_NotifyIconW(NIM_DELETE, &nid);
        PostQuitMessage(0);
        break;

    default:
        return DefWindowProcW(hwnd, msg, wParam, lParam);
    }
    return 0;
}

int RunUI(HINSTANCE hInstance, int nCmdShow, bool runHidden) {
    WNDCLASSW wc = { 0 };
    wc.lpfnWndProc = TrayWndProc;
    wc.hInstance = hInstance;
    wc.lpszClassName = L"TrayWindowClass";
    wc.hIcon = LoadIconW(hInstance, MAKEINTRESOURCEW(101));

    RegisterClassW(&wc);

    mainHwnd = CreateWindowExW(0, L"TrayWindowClass", L"ANT Client",
        WS_OVERLAPPEDWINDOW, 100, 100, 300, 200,
        NULL, NULL, hInstance, NULL);

    if (!runHidden) {
        ShowWindow(mainHwnd, nCmdShow);
    }

    MSG msg;
    while (GetMessageW(&msg, NULL, 0, 0)) {
        TranslateMessage(&msg);
        DispatchMessageW(&msg);
    }

    return 0;
}
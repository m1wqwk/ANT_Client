#include <windows.h>
#include <shellapi.h>
#include <string>
#include <fstream>
#include <chrono>
#include <iomanip>
#include "resource.h"

NOTIFYICONDATA g_nid = {};
HWND g_mainWindow = NULL;
UINT g_taskbarRestartMsg = 0;
HANDLE g_mutex = NULL;

LRESULT CALLBACK WindowProc(HWND hwnd, UINT msg, WPARAM wParam, LPARAM lParam);
void AddTrayIcon(HWND hwnd);
void ShowTrayMenu(HWND hwnd);
void WriteLog(const std::wstring& text);
bool IsSingleInstance();

bool IsSingleInstance() {
    g_mutex = CreateMutexW(NULL, TRUE, L"Global\\ANT_Client_Mutex_2024");

    if (g_mutex == NULL) {
        return false;
    }

    if (GetLastError() == ERROR_ALREADY_EXISTS) {
        CloseHandle(g_mutex);
        g_mutex = NULL;
        return false;
    }

    return true;
}

void AddTrayIcon(HWND hwnd) {
    ZeroMemory(&g_nid, sizeof(g_nid));
    g_nid.cbSize = sizeof(NOTIFYICONDATA);
    g_nid.hWnd = hwnd;
    g_nid.uID = IDI_APP_ICON;
    g_nid.uFlags = NIF_ICON | NIF_MESSAGE | NIF_TIP;
    g_nid.uCallbackMessage = WM_TRAYICON;
    g_nid.hIcon = LoadIconW(GetModuleHandleW(NULL), MAKEINTRESOURCEW(IDI_APP_ICON));

    wcscpy_s(g_nid.szTip, L"ANT Client");

    Shell_NotifyIconW(NIM_ADD, &g_nid);
}

void ShowTrayMenu(HWND hwnd) {
    POINT pt;
    GetCursorPos(&pt);

    HMENU hMenu = LoadMenuW(GetModuleHandleW(NULL), MAKEINTRESOURCEW(IDR_TRAY_MENU));
    if (hMenu) {
        HMENU hSubMenu = GetSubMenu(hMenu, 0);

        SetForegroundWindow(hwnd);
        TrackPopupMenu(hSubMenu, TPM_BOTTOMALIGN | TPM_LEFTALIGN,
            pt.x, pt.y, 0, hwnd, NULL);

        DestroyMenu(hMenu);
    }
}

void WriteLog(const std::wstring& text) {
    std::wofstream logFile("ant_client.log", std::ios::app);
    if (!logFile.is_open()) return;

    auto now = std::chrono::system_clock::now();
    auto timeT = std::chrono::system_clock::to_time_t(now);
    tm localTime;
    localtime_s(&localTime, &timeT);

    logFile << std::put_time(&localTime, L"[%Y-%m-%d %H:%M:%S] ")
        << text << std::endl;
}

LRESULT CALLBACK WindowProc(HWND hwnd, UINT msg, WPARAM wParam, LPARAM lParam) {
    if (msg == g_taskbarRestartMsg) {
        WriteLog(L"Taskbar restarted - re-adding tray icon");
        AddTrayIcon(hwnd);
        return 0;
    }

    switch (msg) {
    case WM_CREATE: {
        WriteLog(L"Window created");
        return 0;
    }

    case WM_PAINT: {
        PAINTSTRUCT ps;
        HDC hdc = BeginPaint(hwnd, &ps);

        RECT rect;
        GetClientRect(hwnd, &rect);

        HFONT hFont = CreateFontW(
            28, 0, 0, 0,
            FW_SEMIBOLD, FALSE, FALSE, FALSE,
            DEFAULT_CHARSET, OUT_DEFAULT_PRECIS, CLIP_DEFAULT_PRECIS,
            DEFAULT_QUALITY, DEFAULT_PITCH | FF_DONTCARE,
            L"Segoe UI"
        );

        SelectObject(hdc, hFont);
        SetBkMode(hdc, TRANSPARENT);
        SetTextColor(hdc, RGB(0, 51, 102));

        DrawTextW(hdc, L"ANT Antivirus Client", -1, &rect,
            DT_CENTER | DT_VCENTER | DT_SINGLELINE);

        DeleteObject(hFont);
        EndPaint(hwnd, &ps);
        return 0;
    }

    case WM_TRAYICON:
        if (lParam == WM_LBUTTONUP) {
            WriteLog(L"Tray icon: left click");
            ShowWindow(hwnd, SW_SHOW);
            SetForegroundWindow(hwnd);
        }
        else if (lParam == WM_RBUTTONUP) {
            WriteLog(L"Tray icon: right click");
            ShowTrayMenu(hwnd);
        }
        break;

    case WM_COMMAND:
        switch (LOWORD(wParam)) {
        case IDM_OPEN:
            WriteLog(L"Menu command: Open");
            ShowWindow(hwnd, SW_SHOW);
            SetForegroundWindow(hwnd);
            break;

        case IDM_EXIT:
        case IDM_FILE_EXIT:
            WriteLog(L"Menu command: Exit");
            DestroyWindow(hwnd);
            break;
        }
        break;

    case WM_CLOSE:
        WriteLog(L"Window close requested - hiding to tray");
        ShowWindow(hwnd, SW_HIDE);
        return 0;

    case WM_DESTROY:
        WriteLog(L"Window destroyed");
        PostQuitMessage(0);
        return 0;
    }

    return DefWindowProcW(hwnd, msg, wParam, lParam);
}

int WINAPI wWinMain(
    HINSTANCE hInstance,
    HINSTANCE hPrevInstance,
    LPWSTR lpCmdLine,
    int nShowCmd
) {
    UNREFERENCED_PARAMETER(hPrevInstance);

    WriteLog(L"=== Application started ===");

    if (!IsSingleInstance()) {
        MessageBoxW(NULL,
            L"Application is already running!",
            L"ANT Client - Error",
            MB_OK | MB_ICONSTOP);
        WriteLog(L"Another instance detected - exiting");
        return 0;
    }

    g_taskbarRestartMsg = RegisterWindowMessageW(L"TaskbarCreated");

    const wchar_t CLASS_NAME[] = L"ANT_Client_MainWindowClass";

    WNDCLASSW wc = {};
    wc.lpfnWndProc = WindowProc;
    wc.hInstance = hInstance;
    wc.lpszClassName = CLASS_NAME;
    wc.hIcon = LoadIconW(hInstance, MAKEINTRESOURCEW(IDI_APP_ICON));
    wc.hCursor = LoadCursorW(NULL, IDC_ARROW);
    wc.lpszMenuName = MAKEINTRESOURCEW(IDR_MAIN_MENU);
    wc.hbrBackground = (HBRUSH)(COLOR_WINDOW + 1);
    wc.style = CS_HREDRAW | CS_VREDRAW;

    if (!RegisterClassW(&wc)) {
        WriteLog(L"ERROR: Cannot register window class");
        MessageBoxW(NULL, L"Failed to register window class!", L"Error", MB_OK | MB_ICONERROR);
        return 0;
    }

    g_mainWindow = CreateWindowExW(
        0,
        CLASS_NAME,
        L"ANT Client",
        WS_OVERLAPPEDWINDOW,
        CW_USEDEFAULT, CW_USEDEFAULT,
        500, 400,
        NULL, NULL,
        hInstance, NULL
    );

    if (g_mainWindow == NULL) {
        WriteLog(L"ERROR: Cannot create main window");
        MessageBoxW(NULL, L"Failed to create window!", L"Error", MB_OK | MB_ICONERROR);
        return 0;
    }

    WriteLog(L"Main window created successfully");

    AddTrayIcon(g_mainWindow);
    WriteLog(L"Tray icon added");

    std::wstring cmdLine(lpCmdLine);
    if (cmdLine.find(L"--hidden") != std::wstring::npos) {
        WriteLog(L"Starting in hidden mode");
        ShowWindow(g_mainWindow, SW_HIDE);
    }
    else {
        WriteLog(L"Starting in normal mode");
        ShowWindow(g_mainWindow, nShowCmd);
        UpdateWindow(g_mainWindow);
    }

    MSG msg = {};
    while (GetMessageW(&msg, NULL, 0, 0)) {
        TranslateMessage(&msg);
        DispatchMessageW(&msg);
    }

    Shell_NotifyIconW(NIM_DELETE, &g_nid);

    if (g_mutex) {
        ReleaseMutex(g_mutex);
        CloseHandle(g_mutex);
    }

    WriteLog(L"=== Application terminated ===");
    return 0;
}
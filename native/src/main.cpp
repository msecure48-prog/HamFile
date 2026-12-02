#define UNICODE
#define _UNICODE
#include <windows.h>
#include <commctrl.h>

#pragma comment(lib, "comctl32.lib")

static const wchar_t CLASS_NAME[] = L"HamFileNativeWindow";

static LRESULT CALLBACK WindowProc(HWND hwnd, UINT message, WPARAM wParam, LPARAM lParam)
{
    switch (message)
    {
    case WM_CREATE:
        CreateWindowExW(0, L"STATIC", L"\u0647\u0645\u200c\u0641\u0627\u06cc\u0644",
            WS_CHILD | WS_VISIBLE | SS_RIGHT,
            30, 24, 500, 42, hwnd, nullptr, nullptr, nullptr);

        CreateWindowExW(0, L"STATIC",
            L"\u0646\u0633\u062e\u0647 \u0628\u0648\u0645\u06cc Windows \u2014 \u062f\u0631 \u062d\u0627\u0644 \u062a\u0648\u0633\u0639\u0647",
            WS_CHILD | WS_VISIBLE | SS_RIGHT,
            30, 72, 500, 28, hwnd, nullptr, nullptr, nullptr);

        CreateWindowExW(0, L"BUTTON",
            L"\u0627\u0631\u0633\u0627\u0644 \u0641\u0627\u06cc\u0644",
            WS_CHILD | WS_VISIBLE | BS_PUSHBUTTON,
            360, 135, 160, 42, hwnd, reinterpret_cast<HMENU>(101), nullptr, nullptr);

        CreateWindowExW(0, L"BUTTON",
            L"\u062f\u0631\u06cc\u0627\u0641\u062a \u0641\u0627\u06cc\u0644",
            WS_CHILD | WS_VISIBLE | BS_PUSHBUTTON,
            190, 135, 160, 42, hwnd, reinterpret_cast<HMENU>(102), nullptr, nullptr);

        CreateWindowExW(0, L"STATIC",
            L"\u0648\u0636\u0639\u06cc\u062a: \u0646\u0645\u0648\u0646\u0647 \u0627\u0648\u0644\u06cc\u0647 \u0627\u062c\u0631\u0627 \u0634\u062f\u0647 \u0627\u0633\u062a.",
            WS_CHILD | WS_VISIBLE | SS_RIGHT,
            30, 220, 500, 28, hwnd, nullptr, nullptr, nullptr);
        return 0;

    case WM_COMMAND:
        if (LOWORD(wParam) == 101 || LOWORD(wParam) == 102)
        {
            MessageBoxW(hwnd,
                L"\u0627\u06cc\u0646 \u0628\u062e\u0634 \u062f\u0631 \u0645\u0631\u062d\u0644\u0647 \u0628\u0639\u062f \u067e\u06cc\u0627\u062f\u0647\u200c\u0633\u0627\u0632\u06cc \u0645\u06cc\u200c\u0634\u0648\u062f.",
                L"HamFile", MB_OK | MB_ICONINFORMATION);
        }
        return 0;

    case WM_DESTROY:
        PostQuitMessage(0);
        return 0;
    }
    return DefWindowProcW(hwnd, message, wParam, lParam);
}

int WINAPI wWinMain(HINSTANCE instance, HINSTANCE, PWSTR, int showCommand)
{
    INITCOMMONCONTROLSEX controls = { sizeof(controls), ICC_PROGRESS_CLASS };
    InitCommonControlsEx(&controls);

    WNDCLASSW wc = {};
    wc.lpfnWndProc = WindowProc;
    wc.hInstance = instance;
    wc.lpszClassName = CLASS_NAME;
    wc.hCursor = LoadCursorW(nullptr, IDC_ARROW);
    wc.hbrBackground = reinterpret_cast<HBRUSH>(COLOR_WINDOW + 1);
    wc.hIcon = LoadIconW(nullptr, IDI_APPLICATION);

    if (!RegisterClassW(&wc))
        return 1;

    HWND hwnd = CreateWindowExW(
        0, CLASS_NAME, L"HamFile | \u0647\u0645\u200c\u0641\u0627\u06cc\u0644",
        WS_OVERLAPPED | WS_CAPTION | WS_SYSMENU | WS_MINIMIZEBOX,
        CW_USEDEFAULT, CW_USEDEFAULT, 580, 340,
        nullptr, nullptr, instance, nullptr);

    if (!hwnd)
        return 2;

    ShowWindow(hwnd, showCommand);
    UpdateWindow(hwnd);

    MSG msg = {};
    while (GetMessageW(&msg, nullptr, 0, 0) > 0)
    {
        TranslateMessage(&msg);
        DispatchMessageW(&msg);
    }
    return static_cast<int>(msg.wParam);
}

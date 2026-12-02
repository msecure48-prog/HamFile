#define UNICODE
#define _UNICODE
#define WIN32_LEAN_AND_MEAN
#define NOMINMAX
#include <windows.h>
#include <commctrl.h>
#include <commdlg.h>
#include <process.h>
#include <string>
#include <vector>
#include "transfer.h"

#pragma comment(lib, "comctl32.lib")
#pragma comment(lib, "comdlg32.lib")

static const wchar_t CLASS_NAME[] = L"HamFileNativeWindow";
static const UINT WM_TRANSFER_DONE = WM_APP + 10;
static HWND g_host = nullptr, g_key = nullptr, g_status = nullptr;
static bool g_busy = false;

struct WorkResult {
    bool ok;
    std::wstring message;
};

static std::wstring control_text(HWND h) {
    int n = GetWindowTextLengthW(h);
    std::wstring s((size_t)n + 1, L'\0');
    GetWindowTextW(h, &s[0], n + 1);
    s.resize((size_t)n);
    return s;
}

static std::string to_utf8(const std::wstring& s) {
    if (s.empty()) return std::string();
    int n = WideCharToMultiByte(CP_UTF8, WC_ERR_INVALID_CHARS, s.c_str(),
                                (int)s.size(), nullptr, 0, nullptr, nullptr);
    if (n <= 0) return std::string();
    std::string out((size_t)n, '\0');
    if (!WideCharToMultiByte(CP_UTF8, WC_ERR_INVALID_CHARS, s.c_str(),
                             (int)s.size(), &out[0], n, nullptr, nullptr))
        return std::string();
    return out;
}

static void set_status(const wchar_t* text) {
    SetWindowTextW(g_status, text);
}

static void finish(HWND hwnd, WorkResult* result) {
    g_busy = false;
    EnableWindow(GetDlgItem(hwnd, 101), TRUE);
    EnableWindow(GetDlgItem(hwnd, 102), TRUE);
    set_status(result->message.c_str());
    MessageBoxW(hwnd, result->message.c_str(), L"HamFile",
                result->ok ? MB_OK | MB_ICONINFORMATION : MB_OK | MB_ICONERROR);
    delete result;
}

struct SendTask {
    HWND hwnd;
    std::wstring host, path;
    std::string key;
};

static unsigned __stdcall send_worker(void* raw) {
    SendTask* task = static_cast<SendTask*>(raw);
    WorkResult* result = new WorkResult();
    result->ok = hamfile::send_file(task->host, 45872, task->path, task->key, result->message);
    if (result->ok) result->message = L"فایل با موفقیت ارسال و توسط مقصد تأیید شد.";
    PostMessageW(task->hwnd, WM_TRANSFER_DONE, 0, (LPARAM)result);
    delete task;
    return 0;
}

struct ReceiveTask {
    HWND hwnd;
    std::wstring folder;
    std::string key;
};

static unsigned __stdcall receive_worker(void* raw) {
    ReceiveTask* task = static_cast<ReceiveTask*>(raw);
    WorkResult* result = new WorkResult();
    std::wstring saved;
    result->ok = hamfile::receive_one(45872, task->folder, task->key, saved, result->message);
    if (result->ok) result->message = L"دریافت فایل کامل شد:\n" + saved;
    PostMessageW(task->hwnd, WM_TRANSFER_DONE, 0, (LPARAM)result);
    delete task;
    return 0;
}

static void start_send(HWND hwnd) {
    if (g_busy) return;
    std::wstring host = control_text(g_host);
    std::wstring key_text = control_text(g_key);
    if (host.empty() || key_text.size() < 8) {
        MessageBoxW(hwnd, L"IP مقصد و کلید مشترک (حداقل ۸ نویسه) را وارد کنید.",
                    L"HamFile", MB_OK | MB_ICONWARNING);
        return;
    }

    wchar_t path[MAX_PATH] = {};
    OPENFILENAMEW ofn = {};
    ofn.lStructSize = sizeof(ofn);
    ofn.hwndOwner = hwnd;
    ofn.lpstrFile = path;
    ofn.nMaxFile = MAX_PATH;
    ofn.lpstrFilter = L"همه فایل‌ها (*.*)\0*.*\0\0";
    ofn.Flags = OFN_FILEMUSTEXIST | OFN_PATHMUSTEXIST;
    ofn.lpstrTitle = L"انتخاب فایل برای ارسال";
    if (!GetOpenFileNameW(&ofn)) return;

    SendTask* task = new SendTask();
    task->hwnd = hwnd; task->host = host; task->path = path; task->key = to_utf8(key_text);
    if (task->key.empty()) { delete task; MessageBoxW(hwnd,L"کلید واردشده معتبر نیست.",L"HamFile",MB_OK|MB_ICONERROR); return; }

    g_busy = true;
    EnableWindow(GetDlgItem(hwnd, 101), FALSE);
    EnableWindow(GetDlgItem(hwnd, 102), FALSE);
    set_status(L"در حال اتصال و ارسال فایل...");
    uintptr_t thread = _beginthreadex(nullptr, 0, send_worker, task, 0, nullptr);
    if (!thread) {
        delete task; g_busy = false;
        EnableWindow(GetDlgItem(hwnd,101),TRUE); EnableWindow(GetDlgItem(hwnd,102),TRUE);
        set_status(L"ساخت رشته ارسال ناموفق بود.");
        return;
    }
    CloseHandle((HANDLE)thread);
}

static void start_receive(HWND hwnd) {
    if (g_busy) return;
    std::wstring key_text = control_text(g_key);
    if (key_text.size() < 8) {
        MessageBoxW(hwnd, L"ابتدا کلید مشترک (حداقل ۸ نویسه) را وارد کنید.",
                    L"HamFile", MB_OK | MB_ICONWARNING);
        return;
    }
    wchar_t folder[MAX_PATH] = {};
    GetModuleFileNameW(nullptr, folder, MAX_PATH);
    std::wstring dir(folder);
    size_t slash = dir.find_last_of(L"\\/");
    dir = slash == std::wstring::npos ? L"." : dir.substr(0, slash);
    dir += L"\\Received";

    ReceiveTask* task = new ReceiveTask();
    task->hwnd = hwnd; task->folder = dir; task->key = to_utf8(key_text);
    if (task->key.empty()) { delete task; MessageBoxW(hwnd,L"کلید واردشده معتبر نیست.",L"HamFile",MB_OK|MB_ICONERROR); return; }

    g_busy = true;
    EnableWindow(GetDlgItem(hwnd, 101), FALSE);
    EnableWindow(GetDlgItem(hwnd, 102), FALSE);
    set_status(L"حالت دریافت فعال شد؛ منتظر یک فایل روی پورت 45872...");
    uintptr_t thread = _beginthreadex(nullptr, 0, receive_worker, task, 0, nullptr);
    if (!thread) {
        delete task; g_busy = false;
        EnableWindow(GetDlgItem(hwnd,101),TRUE); EnableWindow(GetDlgItem(hwnd,102),TRUE);
        set_status(L"ساخت رشته دریافت ناموفق بود.");
        return;
    }
    CloseHandle((HANDLE)thread);
}

static LRESULT CALLBACK WindowProc(HWND hwnd, UINT message, WPARAM wParam, LPARAM lParam) {
    switch (message) {
    case WM_CREATE:
        CreateWindowExW(0,L"STATIC",L"هم‌فایل",WS_CHILD|WS_VISIBLE|SS_RIGHT,
            28,18,500,38,hwnd,nullptr,nullptr,nullptr);
        CreateWindowExW(0,L"STATIC",L"ارسال مستقیم فایل در شبکه داخلی",WS_CHILD|WS_VISIBLE|SS_RIGHT,
            28,55,500,25,hwnd,nullptr,nullptr,nullptr);

        CreateWindowExW(0,L"STATIC",L"IP مقصد:",WS_CHILD|WS_VISIBLE|SS_RIGHT,
            360,102,150,24,hwnd,nullptr,nullptr,nullptr);
        g_host=CreateWindowExW(WS_EX_CLIENTEDGE,L"EDIT",L"10.102.62.99",
            WS_CHILD|WS_VISIBLE|ES_AUTOHSCROLL,28,100,310,26,hwnd,(HMENU)201,nullptr,nullptr);

        CreateWindowExW(0,L"STATIC",L"کلید مشترک شبکه:",WS_CHILD|WS_VISIBLE|SS_RIGHT,
            360,143,150,24,hwnd,nullptr,nullptr,nullptr);
        g_key=CreateWindowExW(WS_EX_CLIENTEDGE,L"EDIT",L"",
            WS_CHILD|WS_VISIBLE|ES_PASSWORD|ES_AUTOHSCROLL,28,141,310,26,hwnd,(HMENU)202,nullptr,nullptr);

        CreateWindowExW(0,L"BUTTON",L"ارسال فایل",WS_CHILD|WS_VISIBLE|BS_PUSHBUTTON,
            300,190,210,42,hwnd,(HMENU)101,nullptr,nullptr);
        CreateWindowExW(0,L"BUTTON",L"فعال‌کردن دریافت",WS_CHILD|WS_VISIBLE|BS_PUSHBUTTON,
            70,190,210,42,hwnd,(HMENU)102,nullptr,nullptr);

        g_status=CreateWindowExW(0,L"STATIC",L"وضعیت: آماده",
            WS_CHILD|WS_VISIBLE|SS_RIGHT,28,252,500,45,hwnd,(HMENU)203,nullptr,nullptr);
        return 0;

    case WM_COMMAND:
        if (LOWORD(wParam)==101) { start_send(hwnd); return 0; }
        if (LOWORD(wParam)==102) { start_receive(hwnd); return 0; }
        return 0;

    case WM_TRANSFER_DONE:
        finish(hwnd,reinterpret_cast<WorkResult*>(lParam));
        return 0;

    case WM_DESTROY:
        PostQuitMessage(0);
        return 0;
    }
    return DefWindowProcW(hwnd,message,wParam,lParam);
}

int WINAPI wWinMain(HINSTANCE instance,HINSTANCE,PWSTR,int showCommand) {
    INITCOMMONCONTROLSEX controls={sizeof(controls),ICC_PROGRESS_CLASS};
    InitCommonControlsEx(&controls);
    WNDCLASSW wc={};
    wc.lpfnWndProc=WindowProc; wc.hInstance=instance; wc.lpszClassName=CLASS_NAME;
    wc.hCursor=LoadCursorW(nullptr,IDC_ARROW);
    wc.hbrBackground=reinterpret_cast<HBRUSH>(COLOR_WINDOW+1);
    wc.hIcon=LoadIconW(nullptr,IDI_APPLICATION);
    if(!RegisterClassW(&wc)) return 1;
    HWND hwnd=CreateWindowExW(0,CLASS_NAME,L"HamFile | هم‌فایل",
        WS_OVERLAPPED|WS_CAPTION|WS_SYSMENU|WS_MINIMIZEBOX,
        CW_USEDEFAULT,CW_USEDEFAULT,580,350,nullptr,nullptr,instance,nullptr);
    if(!hwnd) return 2;
    ShowWindow(hwnd,showCommand); UpdateWindow(hwnd);
    MSG msg={};
    while(GetMessageW(&msg,nullptr,0,0)>0) { TranslateMessage(&msg); DispatchMessageW(&msg); }
    return (int)msg.wParam;
}

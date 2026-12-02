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
#include <cstdlib>
#include "transfer.h"

#pragma comment(lib, "comctl32.lib")
#pragma comment(lib, "comdlg32.lib")

static const wchar_t CLASS_NAME[] = L"HamFileNativeWindow";
static const UINT WM_TRANSFER_DONE = WM_APP + 10;
static HWND g_octets[4] = {};
static HWND g_key = nullptr, g_status = nullptr;
static bool g_busy = false;
static HBRUSH g_bg = nullptr, g_panel = nullptr, g_edit = nullptr;
static HBRUSH g_sendBrush = nullptr, g_receiveBrush = nullptr;

struct WorkResult { bool ok; std::wstring message; };

static std::wstring control_text(HWND h) {
    int n = GetWindowTextLengthW(h);
    std::wstring s((size_t)n + 1, L'\0');
    GetWindowTextW(h, &s[0], n + 1);
    s.resize((size_t)n);
    return s;
}
static std::string to_utf8(const std::wstring& s) {
    if (s.empty()) return {};
    int n = WideCharToMultiByte(CP_UTF8, WC_ERR_INVALID_CHARS, s.c_str(),
        (int)s.size(), nullptr, 0, nullptr, nullptr);
    if (n <= 0) return {};
    std::string out((size_t)n, '\0');
    if (!WideCharToMultiByte(CP_UTF8, WC_ERR_INVALID_CHARS, s.c_str(),
        (int)s.size(), &out[0], n, nullptr, nullptr)) return {};
    return out;
}
static void set_status(const wchar_t* value) {
    SetWindowTextW(g_status, value);
}
static bool get_host(std::wstring& host) {
    host.clear();
    for (int i = 0; i < 4; ++i) {
        std::wstring part = control_text(g_octets[i]);
        if (part.empty() || part.size() > 3) return false;
        for (wchar_t c : part) if (c < L'0' || c > L'9') return false;
        int value = std::wcstol(part.c_str(), nullptr, 10);
        if (value < 0 || value > 255) return false;
        if (i) host += L".";
        host += std::to_wstring(value);
    }
    return true;
}
static void finish(HWND hwnd, WorkResult* result) {
    g_busy = false;
    EnableWindow(GetDlgItem(hwnd, 101), TRUE);
    EnableWindow(GetDlgItem(hwnd, 102), TRUE);
    set_status(result->message.c_str());
    MessageBoxW(hwnd, result->message.c_str(), L"هم‌فایل",
        result->ok ? MB_OK | MB_ICONINFORMATION : MB_OK | MB_ICONERROR);
    delete result;
}
struct SendTask { HWND hwnd; std::wstring host, path; std::string key; };
static unsigned __stdcall send_worker(void* raw) {
    SendTask* task = static_cast<SendTask*>(raw);
    WorkResult* result = new WorkResult();
    result->ok = hamfile::send_file(task->host, 45872, task->path, task->key, result->message);
    if (result->ok) result->message = L"فایل با موفقیت ارسال و توسط مقصد تأیید شد.";
    PostMessageW(task->hwnd, WM_TRANSFER_DONE, 0, (LPARAM)result);
    delete task;
    return 0;
}
struct ReceiveTask { HWND hwnd; std::wstring folder; std::string key; };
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
    std::wstring host, key_text = control_text(g_key);
    if (!get_host(host)) {
        MessageBoxW(hwnd, L"هر چهار بخش IP را با عددی بین ۰ تا ۲۵۵ کامل کنید.",
            L"بررسی نشانی مقصد", MB_OK | MB_ICONWARNING);
        return;
    }
    if (key_text.size() < 8) {
        MessageBoxW(hwnd, L"کلید مشترک شبکه باید حداقل ۸ نویسه باشد.",
            L"بررسی کلید", MB_OK | MB_ICONWARNING);
        return;
    }
    wchar_t path[MAX_PATH] = {};
    OPENFILENAMEW ofn = {};
    ofn.lStructSize = sizeof(ofn); ofn.hwndOwner = hwnd;
    ofn.lpstrFile = path; ofn.nMaxFile = MAX_PATH;
    ofn.lpstrFilter = L"همه فایل‌ها (*.*)\0*.*\0\0";
    ofn.Flags = OFN_FILEMUSTEXIST | OFN_PATHMUSTEXIST;
    ofn.lpstrTitle = L"انتخاب فایل برای ارسال";
    if (!GetOpenFileNameW(&ofn)) return;
    SendTask* task = new SendTask();
    task->hwnd = hwnd; task->host = host; task->path = path; task->key = to_utf8(key_text);
    if (task->key.empty()) { delete task; MessageBoxW(hwnd,L"کلید واردشده معتبر نیست.",L"هم‌فایل",MB_OK|MB_ICONERROR); return; }
    g_busy = true;
    EnableWindow(GetDlgItem(hwnd,101),FALSE); EnableWindow(GetDlgItem(hwnd,102),FALSE);
    set_status(L"در حال اتصال به مقصد و ارسال فایل...");
    uintptr_t thread = _beginthreadex(nullptr,0,send_worker,task,0,nullptr);
    if (!thread) {
        delete task; g_busy=false;
        EnableWindow(GetDlgItem(hwnd,101),TRUE); EnableWindow(GetDlgItem(hwnd,102),TRUE);
        set_status(L"شروع عملیات ارسال ناموفق بود."); return;
    }
    CloseHandle((HANDLE)thread);
}
static void start_receive(HWND hwnd) {
    if (g_busy) return;
    std::wstring key_text = control_text(g_key);
    if (key_text.size() < 8) {
        MessageBoxW(hwnd,L"ابتدا کلید مشترک شبکه را وارد کنید (حداقل ۸ نویسه).",
            L"بررسی کلید",MB_OK|MB_ICONWARNING); return;
    }
    wchar_t folder[MAX_PATH] = {};
    GetModuleFileNameW(nullptr,folder,MAX_PATH);
    std::wstring dir(folder);
    size_t slash=dir.find_last_of(L"\\/");
    dir=slash==std::wstring::npos?L".":dir.substr(0,slash);
    dir+=L"\\Received";
    ReceiveTask* task=new ReceiveTask();
    task->hwnd=hwnd; task->folder=dir; task->key=to_utf8(key_text);
    if(task->key.empty()){delete task;MessageBoxW(hwnd,L"کلید واردشده معتبر نیست.",L"هم‌فایل",MB_OK|MB_ICONERROR);return;}
    g_busy=true;
    EnableWindow(GetDlgItem(hwnd,101),FALSE); EnableWindow(GetDlgItem(hwnd,102),FALSE);
    set_status(L"دریافت فعال است؛ منتظر اتصال و دریافت فایل...");
    uintptr_t thread=_beginthreadex(nullptr,0,receive_worker,task,0,nullptr);
    if(!thread){
        delete task;g_busy=false;
        EnableWindow(GetDlgItem(hwnd,101),TRUE);EnableWindow(GetDlgItem(hwnd,102),TRUE);
        set_status(L"شروع حالت دریافت ناموفق بود.");return;
    }
    CloseHandle((HANDLE)thread);
}
static HWND add_label(HWND parent,const wchar_t* text,int x,int y,int w,int h,int id=0) {
    return CreateWindowExW(0,L"STATIC",text,WS_CHILD|WS_VISIBLE|SS_RIGHT,
        x,y,w,h,parent,(HMENU)(INT_PTR)id,GetModuleHandleW(nullptr),nullptr);
}
static LRESULT CALLBACK WindowProc(HWND hwnd,UINT message,WPARAM wParam,LPARAM lParam) {
    switch(message) {
    case WM_CREATE: {
        g_bg=CreateSolidBrush(RGB(17,27,48));
        g_panel=CreateSolidBrush(RGB(29,43,68));
        g_edit=CreateSolidBrush(RGB(239,245,252));
        g_sendBrush=CreateSolidBrush(RGB(0,151,136));
        g_receiveBrush=CreateSolidBrush(RGB(52,112,190));
        HFONT font=CreateFontW(20,0,0,0,FW_NORMAL,FALSE,FALSE,FALSE,DEFAULT_CHARSET,
            OUT_DEFAULT_PRECIS,CLIP_DEFAULT_PRECIS,CLEARTYPE_QUALITY,DEFAULT_PITCH,L"Tahoma");
        HFONT titleFont=CreateFontW(30,0,0,0,FW_BOLD,FALSE,FALSE,FALSE,DEFAULT_CHARSET,
            OUT_DEFAULT_PRECIS,CLIP_DEFAULT_PRECIS,CLEARTYPE_QUALITY,DEFAULT_PITCH,L"Tahoma");
        HWND title=CreateWindowExW(0,L"STATIC",L"هم‌فایل",WS_CHILD|WS_VISIBLE|SS_RIGHT,
            420,24,220,44,hwnd,nullptr,nullptr,nullptr);
        SendMessageW(title,WM_SETFONT,(WPARAM)titleFont,TRUE);
        HWND subtitle=add_label(hwnd,L"ارسال و دریافت سریع در شبکه داخلی",350,70,290,28);
        SendMessageW(subtitle,WM_SETFONT,(WPARAM)font,TRUE);
        // Main cards
        CreateWindowExW(0,L"STATIC",L"",WS_CHILD|WS_VISIBLE|SS_LEFT,
            35,120,610,145,hwnd,(HMENU)300,nullptr,nullptr);
        add_label(hwnd,L"نشانی IP مقصد",440,132,185,28);
        const int xs[4]={390,300,210,120};
        for(int i=0;i<4;++i) {
            g_octets[i]=CreateWindowExW(WS_EX_CLIENTEDGE,L"EDIT",
                i==0?L"10":i==1?L"102":i==2?L"62":L"99",
                WS_CHILD|WS_VISIBLE|ES_CENTER|ES_NUMBER|ES_AUTOHSCROLL,
                xs[i],174,64,38,hwnd,(HMENU)(INT_PTR)(210+i),nullptr,nullptr);
            SendMessageW(g_octets[i],EM_SETLIMITTEXT,3,0);
            SendMessageW(g_octets[i],WM_SETFONT,(WPARAM)font,TRUE);
            if(i<3) {
                HWND dot=CreateWindowExW(0,L"STATIC",L".",WS_CHILD|WS_VISIBLE|SS_CENTER,
                    xs[i]-27,174,20,38,hwnd,nullptr,nullptr,nullptr);
                SendMessageW(dot,WM_SETFONT,(WPARAM)titleFont,TRUE);
            }
        }
        HWND hint=add_label(hwnd,L"هر کادر یک بخش از IP است؛ نمونه: 10 . 102 . 62 . 99",90,222,535,24);
        SendMessageW(hint,WM_SETFONT,(WPARAM)font,TRUE);
        CreateWindowExW(0,L"STATIC",L"",WS_CHILD|WS_VISIBLE|SS_LEFT,
            35,282,610,105,hwnd,(HMENU)301,nullptr,nullptr);
        add_label(hwnd,L"کلید مشترک شبکه",440,292,185,26);
        g_key=CreateWindowExW(WS_EX_CLIENTEDGE,L"EDIT",L"",
            WS_CHILD|WS_VISIBLE|ES_PASSWORD|ES_AUTOHSCROLL,
            85,326,540,32,hwnd,(HMENU)202,nullptr,nullptr);
        SendMessageW(g_key,EM_SETLIMITTEXT,128,0);
        SendMessageW(g_key,WM_SETFONT,(WPARAM)font,TRUE);
        HWND send=CreateWindowExW(0,L"BUTTON",L"ارسال فایل",
            WS_CHILD|WS_VISIBLE|BS_PUSHBUTTON,350,405,275,48,hwnd,(HMENU)101,nullptr,nullptr);
        HWND receive=CreateWindowExW(0,L"BUTTON",L"فعال‌کردن دریافت",
            WS_CHILD|WS_VISIBLE|BS_PUSHBUTTON,85,405,245,48,hwnd,(HMENU)102,nullptr,nullptr);
        SendMessageW(send,WM_SETFONT,(WPARAM)font,TRUE);
        SendMessageW(receive,WM_SETFONT,(WPARAM)font,TRUE);
        g_status=CreateWindowExW(0,L"STATIC",L"● آماده به کار",
            WS_CHILD|WS_VISIBLE|SS_RIGHT,45,466,590,28,hwnd,(HMENU)203,nullptr,nullptr);
        SendMessageW(g_status,WM_SETFONT,(WPARAM)font,TRUE);
        return 0;
    }
    case WM_COMMAND:
        if(LOWORD(wParam)==101){start_send(hwnd);return 0;}
        if(LOWORD(wParam)==102){start_receive(hwnd);return 0;}
        if(HIWORD(wParam)==EN_CHANGE && LOWORD(wParam)>=210 && LOWORD(wParam)<=212) {
            HWND current=(HWND)lParam;
            if(GetWindowTextLengthW(current)==3) {
                int next=LOWORD(wParam)-209;
                SetFocus(g_octets[next]);
                SendMessageW(g_octets[next],EM_SETSEL,0,-1);
            }
            return 0;
        }
        return 0;
    case WM_CTLCOLORSTATIC: {
        HDC dc=(HDC)wParam;
        SetTextColor(dc,RGB(232,240,250));
        if(GetDlgCtrlID((HWND)lParam)==300 || GetDlgCtrlID((HWND)lParam)==301) {
            SetBkColor(dc,RGB(29,43,68));
            return (LRESULT)g_panel;
        }
        SetBkColor(dc,RGB(17,27,48));
        return (LRESULT)g_bg;
    }
    case WM_CTLCOLOREDIT: {
        HDC dc=(HDC)wParam;
        SetTextColor(dc,RGB(22,35,55));
        SetBkColor(dc,RGB(239,245,252));
        return (LRESULT)g_edit;
    }
    case WM_CTLCOLORBTN: {
        HDC dc=(HDC)wParam;
        HWND button=(HWND)lParam;
        if(GetDlgCtrlID(button)==101){SetTextColor(dc,RGB(255,255,255));SetBkColor(dc,RGB(0,151,136));return (LRESULT)g_sendBrush;}
        SetTextColor(dc,RGB(255,255,255));SetBkColor(dc,RGB(52,112,190));return (LRESULT)g_receiveBrush;
    }
    case WM_ERASEBKGND: {
        RECT r;GetClientRect(hwnd,&r);FillRect((HDC)wParam,&r,g_bg);return 1;
    }
    case WM_TRANSFER_DONE:
        finish(hwnd,reinterpret_cast<WorkResult*>(lParam));return 0;
    case WM_DESTROY:
        if(g_bg)DeleteObject(g_bg);if(g_panel)DeleteObject(g_panel);if(g_edit)DeleteObject(g_edit);
        if(g_sendBrush)DeleteObject(g_sendBrush);if(g_receiveBrush)DeleteObject(g_receiveBrush);
        PostQuitMessage(0);return 0;
    }
    return DefWindowProcW(hwnd,message,wParam,lParam);
}
int WINAPI wWinMain(HINSTANCE instance,HINSTANCE,PWSTR,int showCommand) {
    INITCOMMONCONTROLSEX controls={sizeof(controls),ICC_PROGRESS_CLASS};
    InitCommonControlsEx(&controls);
    WNDCLASSW wc={};
    wc.lpfnWndProc=WindowProc;wc.hInstance=instance;wc.lpszClassName=CLASS_NAME;
    wc.hCursor=LoadCursorW(nullptr,IDC_ARROW);wc.hbrBackground=nullptr;
    wc.hIcon=LoadIconW(nullptr,IDI_APPLICATION);
    if(!RegisterClassW(&wc))return 1;
    HWND hwnd=CreateWindowExW(0,CLASS_NAME,L"HamFile | هم‌فایل",
        WS_OVERLAPPED|WS_CAPTION|WS_SYSMENU|WS_MINIMIZEBOX,
        CW_USEDEFAULT,CW_USEDEFAULT,700,555,nullptr,nullptr,instance,nullptr);
    if(!hwnd)return 2;
    ShowWindow(hwnd,showCommand);UpdateWindow(hwnd);
    MSG msg={};
    while(GetMessageW(&msg,nullptr,0,0)>0){TranslateMessage(&msg);DispatchMessageW(&msg);}
    return (int)msg.wParam;
}
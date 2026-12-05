#define UNICODE
#define _UNICODE
#define WIN32_LEAN_AND_MEAN
#define NOMINMAX
#include <windows.h>
#include <commdlg.h>
#include <commctrl.h>
#include <shlobj.h>
#include <shellapi.h>
#include <process.h>
#include <string>
#include <vector>
#include <algorithm>
#include <cstdlib>
#include "transfer.h"

static const wchar_t MAIN_CLASS[]=L"HamFileMain";
static const wchar_t BOOK_CLASS[]=L"HamFileBook";
static const wchar_t SETTINGS_CLASS[]=L"HamFileSettings";
static const UINT WM_DONE=WM_APP+10;
static const UINT WM_PROGRESS=WM_APP+11;
static const UINT WM_FILE_RECEIVED=WM_APP+12;
static const UINT WM_FILE_PENDING=WM_APP+13;
enum { ID_SEND=101, ID_RECEIVE=102, ID_BOOK=103, ID_SETTINGS=104,
       ID_KEY=201, ID_SAVE_KEY=202, ID_PORT=203, ID_FOLDER=204, ID_ALLOWED=205, ID_BROWSE_FOLDER=206, ID_CONTACTS=301, ID_NAME=302,
       ID_CONTACT_IP=303, ID_ADD=304, ID_DELETE=305, ID_USE=306, ID_OPEN_FOLDER=307, ID_DOWNLOAD=308, ID_HISTORY=309, ID_REJECT=310, ID_ADD_FILES=311, ID_SEND_ALL=312, ID_RECEIVED_LIST=313, ID_OPEN_RECEIVED=314, ID_OPEN_RECEIVED_FOLDER=315, ID_ACCEPT_GROUP=316, ID_DOWNLOAD_GROUP=317 };
struct Contact { std::wstring name, ip; };
struct Result { bool ok; std::wstring message; };
struct SendTask { HWND hwnd; std::vector<std::wstring> hosts, paths; std::string key; unsigned short port; };
struct ReceiveTask { HWND hwnd; std::wstring folder; std::string key,allowed; unsigned short port; };
struct ProgressUpdate { uint64_t sent, total; };
struct PendingFile { std::wstring name, sender; uint64_t size; };

static HWND g_main_window=nullptr;
static HWND g_clock_label=nullptr;
static HWND g_message_box=nullptr;
static HWND g_octet[4]={},g_status=nullptr,g_book=nullptr,g_settings=nullptr,g_file_info=nullptr,g_targets_info=nullptr,g_progress=nullptr,g_pending_info=nullptr,g_download=nullptr,g_reject=nullptr;
static std::wstring g_selected_path;
static std::wstring g_data_dir, g_legacy_exe_dir, g_default_receive_dir, g_legacy_receive_dir;
static std::wstring g_key=L"۱۲۳۴۵۶۷۸۹۱۲۳۴۵۶۷۸۹",g_receive_dir=L"",g_allowed_senders=L"10.102.62.0/24,10.102.162.0/24";
static unsigned short g_port=45872;
static std::vector<Contact> g_contacts;
static std::vector<std::wstring> g_target_hosts;
static std::vector<std::wstring> g_send_paths;
static std::vector<std::wstring> g_received_paths;
static HWND g_send_list=nullptr,g_received_list=nullptr,g_download_group=nullptr;
static std::wstring g_pending_sender;
static bool g_busy=false;
static bool g_receiving=false;
static volatile LONG g_stop_receive=0;
static volatile LONG g_approval_decision=0;
static HANDLE g_approval_event=nullptr;
static HBRUSH g_bg=nullptr,g_card=nullptr,g_white=nullptr,g_teal=nullptr,g_blue=nullptr,g_clock_brush=nullptr;
static HBRUSH g_popup_bg=nullptr,g_popup_white=nullptr;
static HFONT g_popup_font=nullptr;
static HFONT g_ui_font=nullptr;
static std::wstring persian_digits(const std::wstring& value) {
    static const wchar_t* digits[]= {L"۰",L"۱",L"۲",L"۳",L"۴",L"۵",L"۶",L"۷",L"۸",L"۹"};
    std::wstring out;
    for(wchar_t c:value) {
        if(c>=L'0' && c<=L'9') out+=digits[c-L'0'];
        else out+=c;
    }
    return out;
}
static void update_jalali_clock() {
    if(!g_clock_label) return;
    SYSTEMTIME now; GetLocalTime(&now);
    static const wchar_t* weekdays[]={L"یکشنبه",L"دوشنبه",L"سه‌شنبه",L"چهارشنبه",L"پنجشنبه",L"جمعه",L"شنبه"};
    int gy=now.wYear, gm=now.wMonth, gd=now.wDay;
    static const int month_days[]={31,28,31,30,31,30,31,31,30,31,30,31};
    int y=gy-1600, m=gm-1, d=gd-1;
    int day_no=365*y+(y+3)/4-(y+99)/100+(y+399)/400;
    for(int i=0;i<m;++i) day_no+=month_days[i];
    if(m>1 && ((gy%4==0 && gy%100!=0) || gy%400==0)) ++day_no;
    day_no+=d;
    int j_day_no=day_no-79;
    int j_np=j_day_no/12053; j_day_no%=12053;
    int jy=979+33*j_np+4*(j_day_no/1461); j_day_no%=1461;
    if(j_day_no>=366) { jy+=(j_day_no-1)/365; j_day_no=(j_day_no-1)%365; }
    int jm, jd;
    if(j_day_no<186) { jm=1+j_day_no/31; jd=1+j_day_no%31; }
    else { jm=7+(j_day_no-186)/30; jd=1+(j_day_no-186)%30; }
    wchar_t date[32], time[24];
    wsprintfW(date,L"%04d/%02d/%02d",jy,jm,jd);
    wsprintfW(time,L"%02u:%02u:%02u",now.wHour,now.wMinute,now.wSecond);
    std::wstring value=std::wstring(weekdays[now.wDayOfWeek])+L"  |  "+persian_digits(date)+L"  |  ساعت "+persian_digits(time);
    SetWindowTextW(g_clock_label,value.c_str());
}
static std::wstring app_file(const wchar_t* name) {
    std::wstring base=g_data_dir.empty()?g_legacy_exe_dir:g_data_dir;
    if(base.empty()) base=L".";
    return base+L"\\"+name;
}
static bool ensure_directory(const std::wstring& path) {
    if(path.empty()) return false;
    if(CreateDirectoryW(path.c_str(),nullptr)) return true;
    return GetLastError()==ERROR_ALREADY_EXISTS;
}
static void copy_files_without_overwrite(const std::wstring& source,const std::wstring& target) {
    if(source.empty()||target.empty()||source==target) return;
    ensure_directory(target);
    std::wstring pattern=source+L"\\*";
    WIN32_FIND_DATAW data={}; HANDLE find=FindFirstFileW(pattern.c_str(),&data);
    if(find==INVALID_HANDLE_VALUE) return;
    do {
        if(data.cFileName[0]==L'.' && (data.cFileName[1]==L'\0' ||
           (data.cFileName[1]==L'.' && data.cFileName[2]==L'\0'))) continue;
        if(data.dwFileAttributes&FILE_ATTRIBUTE_DIRECTORY) continue;
        std::wstring from=source+L"\\"+data.cFileName;
        std::wstring to=target+L"\\"+data.cFileName;
        CopyFileW(from.c_str(),to.c_str(),TRUE);
    } while(FindNextFileW(find,&data));
    FindClose(find);
}
static bool initialize_storage() {
    wchar_t exe[MAX_PATH]={},local[MAX_PATH]={},documents[MAX_PATH]={};
    if(!GetModuleFileNameW(nullptr,exe,MAX_PATH)) return false;
    g_legacy_exe_dir=exe; size_t slash=g_legacy_exe_dir.find_last_of(L"\\/");
    g_legacy_exe_dir=slash==std::wstring::npos?L".":g_legacy_exe_dir.substr(0,slash);
    if(SHGetFolderPathW(nullptr,CSIDL_LOCAL_APPDATA|CSIDL_FLAG_CREATE,nullptr,SHGFP_TYPE_CURRENT,local)!=S_OK)
        return false;
    if(SHGetFolderPathW(nullptr,CSIDL_PERSONAL|CSIDL_FLAG_CREATE,nullptr,SHGFP_TYPE_CURRENT,documents)!=S_OK)
        return false;
    g_data_dir=std::wstring(local)+L"\\HamFile";
    if(!ensure_directory(g_data_dir)) return false;
    g_default_receive_dir=std::wstring(documents)+L"\\HamFile\\Received";
    ensure_directory(std::wstring(documents)+L"\\HamFile");
    if(!ensure_directory(g_default_receive_dir)) return false;
    g_legacy_receive_dir=g_legacy_exe_dir+L"\\Received";

    const wchar_t* migrate[]={L"HamFile.ini",L"history.log"};
    for(const wchar_t* name:migrate) {
        std::wstring old_path=g_legacy_exe_dir+L"\\"+name;
        std::wstring new_path=g_data_dir+L"\\"+name;
        if(GetFileAttributesW(new_path.c_str())==INVALID_FILE_ATTRIBUTES)
            CopyFileW(old_path.c_str(),new_path.c_str(),TRUE);
    }
    copy_files_without_overwrite(g_legacy_receive_dir,g_default_receive_dir);
    std::wstring old_pending=g_legacy_receive_dir+L"\\.hamfile_pending";
    std::wstring new_pending=g_data_dir+L"\\Pending";
    ensure_directory(new_pending);
    copy_files_without_overwrite(old_pending,new_pending);
    SetFileAttributesW(new_pending.c_str(),FILE_ATTRIBUTE_HIDDEN);
    return true;
}
static std::wstring get_text(HWND h) {
    int n=GetWindowTextLengthW(h); std::wstring s((size_t)n+1,L'\0');
    GetWindowTextW(h,&s[0],n+1); s.resize((size_t)n); return s;
}
static std::string utf8(const std::wstring& s) {
    if(s.empty()) return {};
    int n=WideCharToMultiByte(CP_UTF8,WC_ERR_INVALID_CHARS,s.c_str(),(int)s.size(),nullptr,0,nullptr,nullptr);
    if(n<=0)return {};
    std::string o((size_t)n,'\0');
    if(!WideCharToMultiByte(CP_UTF8,WC_ERR_INVALID_CHARS,s.c_str(),(int)s.size(),&o[0],n,nullptr,nullptr))return {};
    return o;
}
static bool parse_ip(const std::wstring& s,std::wstring& normalized) {
    int parts[4]={}; size_t start=0;
    for(int i=0;i<4;++i) {
        size_t end=s.find(L'.',start);
        if(i<3 && end==std::wstring::npos)return false;
        if(i==3 && end!=std::wstring::npos)return false;
        std::wstring p=s.substr(start,(end==std::wstring::npos?s.size():end)-start);
        if(p.empty()||p.size()>3)return false;
        for(wchar_t c:p)if(c<L'0'||c>L'9')return false;
        parts[i]=std::wcstol(p.c_str(),nullptr,10); if(parts[i]>255)return false;
        start=end==std::wstring::npos?s.size():end+1;
    }
    normalized=std::to_wstring(parts[0])+L"."+std::to_wstring(parts[1])+L"."+std::to_wstring(parts[2])+L"."+std::to_wstring(parts[3]);
    return true;
}
static bool current_ip(std::wstring& ip) {
    ip.clear();
    for(int i=0;i<4;++i) {
        std::wstring p=get_text(g_octet[i]); if(p.empty()||p.size()>3)return false;
        for(wchar_t c:p)if(c<L'0'||c>L'9')return false;
        int v=std::wcstol(p.c_str(),nullptr,10);if(v>255)return false;
        if(i)ip+=L"."; ip+=std::to_wstring(v);
    }
    return true;
}
static bool allowed_target_ip(const std::wstring& ip) {
    std::wstring norm;if(!parse_ip(ip,norm))return false;
    int a=0,b=0,c=0;swscanf_s(norm.c_str(),L"%d.%d.%d",&a,&b,&c);
    return a==10 && b==102 && (c==62 || c==162);
}
static void set_ip(const std::wstring& ip) {
    size_t st=0;
    for(int i=0;i<4;++i) {
        size_t en=ip.find(L'.',st); std::wstring p=ip.substr(st,(en==std::wstring::npos?ip.size():en)-st);
        SetWindowTextW(g_octet[i],p.c_str()); st=en==std::wstring::npos?ip.size():en+1;
    }
}
static void set_status(const wchar_t* s){if(g_status)SetWindowTextW(g_status,s);}
static void append_history(const std::wstring& line) {
    SYSTEMTIME now;GetLocalTime(&now);
    wchar_t stamp[64];wsprintfW(stamp,L"%04u-%02u-%02u %02u:%02u:%02u | ",now.wYear,now.wMonth,now.wDay,now.wHour,now.wMinute,now.wSecond);
    std::wstring row=stamp+line+L"\r\n";
    int n=WideCharToMultiByte(CP_UTF8,0,row.c_str(),(int)row.size(),nullptr,0,nullptr,nullptr);
    if(n<=0)return;
    std::string bytes((size_t)n,'\0');
    if(!WideCharToMultiByte(CP_UTF8,0,row.c_str(),(int)row.size(),&bytes[0],n,nullptr,nullptr))return;
    std::wstring path=app_file(L"history.log");
    HANDLE file=CreateFileW(path.c_str(),FILE_APPEND_DATA,FILE_SHARE_READ|FILE_SHARE_WRITE,nullptr,OPEN_ALWAYS,FILE_ATTRIBUTE_NORMAL,nullptr);
    if(file!=INVALID_HANDLE_VALUE){DWORD written=0;WriteFile(file,bytes.data(),(DWORD)bytes.size(),&written,nullptr);CloseHandle(file);}
}
static void load_contacts() {
    g_contacts.clear(); std::wstring file=app_file(L"HamFile.ini");
    int count=GetPrivateProfileIntW(L"Contacts",L"Count",0,file.c_str());
    if(count>200)count=200;
    for(int i=0;i<count;++i) {
        wchar_t key[32],name[256],ip[64]; wsprintfW(key,L"C%dName",i);
        GetPrivateProfileStringW(L"Contacts",key,L"",name,256,file.c_str());
        wsprintfW(key,L"C%dIP",i);
        GetPrivateProfileStringW(L"Contacts",key,L"",ip,64,file.c_str());
        std::wstring norm;
        if(name[0]&&parse_ip(ip,norm))g_contacts.push_back({name,norm});
    }
}
static void load_settings() {
    std::wstring file=app_file(L"HamFile.ini");
    int p=GetPrivateProfileIntW(L"Settings",L"Port",45872,file.c_str());
    if(p>=1024 && p<=65535) g_port=(unsigned short)p;
    wchar_t key[2048]={},folder[MAX_PATH]={},allowed[1024]={};
    GetPrivateProfileStringW(L"Settings",L"SharedKey",L"۱۲۳۴۵۶۷۸۹۱۲۳۴۵۶۷۸۹",key,2048,file.c_str()); g_key=key; if(g_key.empty())g_key=L"۱۲۳۴۵۶۷۸۹۱۲۳۴۵۶۷۸۹";
    GetPrivateProfileStringW(L"Settings",L"ReceiveDir",L"",folder,MAX_PATH,file.c_str()); g_receive_dir=folder;
    GetPrivateProfileStringW(L"Settings",L"AllowedSenders",L"10.102.62.0/24,10.102.162.0/24",allowed,1024,file.c_str()); g_allowed_senders=allowed;
    if(g_receive_dir.empty() || g_receive_dir==g_legacy_receive_dir) {
        g_receive_dir=g_default_receive_dir;
        WritePrivateProfileStringW(L"Settings",L"ReceiveDir",g_receive_dir.c_str(),file.c_str());
    }
}
static void save_contacts() {
    std::wstring file=app_file(L"HamFile.ini");
    WritePrivateProfileStringW(L"Contacts",L"Count",std::to_wstring(g_contacts.size()).c_str(),file.c_str());
    for(size_t i=0;i<g_contacts.size();++i) {
        wchar_t k[32]; wsprintfW(k,L"C%uName",(unsigned)i);
        WritePrivateProfileStringW(L"Contacts",k,g_contacts[i].name.c_str(),file.c_str());
        wsprintfW(k,L"C%uIP",(unsigned)i);
        WritePrivateProfileStringW(L"Contacts",k,g_contacts[i].ip.c_str(),file.c_str());
    }
}
static HWND label(HWND p,const wchar_t* t,int x,int y,int w,int h) {
    return CreateWindowExW(0,L"STATIC",t,WS_CHILD|WS_VISIBLE|SS_RIGHT,x,y,w,h,p,nullptr,GetModuleHandleW(nullptr),nullptr);
}
static void finish(HWND h,Result* r) {
    g_busy=false; EnableWindow(GetDlgItem(h,ID_SEND),TRUE);
    EnableWindow(GetDlgItem(h,ID_SEND_ALL),TRUE);
    set_status(r->message.c_str());
    MessageBoxW(h,r->message.c_str(),L"هم‌فایل",r->ok?MB_OK|MB_ICONINFORMATION:MB_OK|MB_ICONERROR);delete r;
}
static unsigned __stdcall send_worker(void* raw) {
    SendTask* t=(SendTask*)raw; Result* r=new Result();
    r->ok=true; unsigned completed=0;
    for(const auto& host:t->hosts) {
        for(size_t i=0;i<t->paths.size();++i) {
            std::wstring error;
            bool ok=hamfile::send_file(host,t->port,t->paths[i],t->key,error,
                [h=t->hwnd](uint64_t sent,uint64_t total) {
                    ProgressUpdate* p=new ProgressUpdate{sent,total};
                    if(!PostMessageW(h,WM_PROGRESS,0,(LPARAM)p)) delete p;
                });
            if(!ok) { r->ok=false; r->message=L"ارسال به "+host+L" ناموفق بود: "+t->paths[i]+L"\n"+error; break; }
            ++completed;
        }
        if(!r->ok)break;
    }
    if(r->ok)r->message=L"ارسال "+std::to_wstring(t->paths.size())+L" فایل به "+std::to_wstring(t->hosts.size())+L" مقصد با موفقیت انجام شد.";
    append_history((r->ok?L"ارسال موفق: ":L"ارسال ناموفق: ")+r->message);
    PostMessageW(t->hwnd,WM_DONE,0,(LPARAM)r);delete t;return 0;
}
static unsigned __stdcall receive_worker(void* raw) {
    ReceiveTask* t=(ReceiveTask*)raw;Result* r=new Result();unsigned count=0;r->ok=true;
    while(InterlockedCompareExchange(&g_stop_receive,0,0)==0) {
        std::wstring saved,error;
        bool ok=hamfile::receive_one(t->port,t->folder,t->key,t->allowed,saved,error,
            [](const std::wstring&,uint64_t,const std::wstring&){ return true; },
            [](){return InterlockedCompareExchange(&g_stop_receive,0,0)!=0;});
        if(ok) {
            ++count; append_history(L"دریافت آماده دانلود: "+saved);
            std::wstring* p=new std::wstring(saved);
            if(!PostMessageW(t->hwnd,WM_FILE_RECEIVED,0,(LPARAM)p)) delete p;
            continue;
        }
        if(InterlockedCompareExchange(&g_stop_receive,0,0)!=0) break;
        const bool fatal =
            error.find(L"راه‌اندازی شبکه ویندوز ناموفق")!=std::wstring::npos ||
            error.find(L"ساخت سوکت ناموفق")!=std::wstring::npos ||
            error.find(L"بازکردن پورت دریافت ناموفق")!=std::wstring::npos ||
            error.find(L"بررسی اتصال ورودی ناموفق")!=std::wstring::npos;
        append_history(L"دریافت ناموفق: "+error);
        if(fatal){r->ok=false;r->message=error;break;}
    }
    if(r->ok)r->message=L"دریافت متوقف شد؛ تعداد فایل‌های آماده دانلود: "+std::to_wstring(count);
    g_receiving=false;PostMessageW(t->hwnd,WM_DONE,0,(LPARAM)r);delete t;return 0;
}
static std::wstring leaf_name(const std::wstring& path) {
    size_t p=path.find_last_of(L"\\/");
    return p==std::wstring::npos?path:path.substr(p+1);
}
static void refresh_send_list() {
    if(!g_send_list)return;
    ListView_DeleteAllItems(g_send_list);
    for(size_t i=0;i<g_send_paths.size();++i) {
        LVITEMW item={};item.mask=LVIF_TEXT;item.iItem=(int)i;
        std::wstring name=leaf_name(g_send_paths[i]);item.pszText=(LPWSTR)name.c_str();
        ListView_InsertItem(g_send_list,&item);
        WIN32_FILE_ATTRIBUTE_DATA data={};
        std::wstring size=L"—";
        if(GetFileAttributesExW(g_send_paths[i].c_str(),GetFileExInfoStandard,&data)) {
            ULARGE_INTEGER n;n.HighPart=data.nFileSizeHigh;n.LowPart=data.nFileSizeLow;
            size=std::to_wstring(n.QuadPart)+L" بایت";
        }
        ListView_SetItemText(g_send_list,(int)i,1,(LPWSTR)size.c_str());
        ListView_SetCheckState(g_send_list,(int)i,TRUE);
    }
}
static void add_files(HWND h) {
    std::vector<wchar_t> buffer(32768,L'\0');OPENFILENAMEW ofn={};ofn.lStructSize=sizeof(ofn);ofn.hwndOwner=h;
    ofn.lpstrFile=buffer.data();ofn.nMaxFile=(DWORD)buffer.size();ofn.lpstrFilter=L"همه فایل‌ها (*.*)\0*.*\0\0";
    ofn.Flags=OFN_FILEMUSTEXIST|OFN_PATHMUSTEXIST|OFN_ALLOWMULTISELECT|OFN_EXPLORER;ofn.lpstrTitle=L"افزودن فایل به فهرست ارسال";
    if(!GetOpenFileNameW(&ofn))return;
    std::vector<std::wstring> paths;wchar_t* p=buffer.data();std::wstring first=p;p+=first.size()+1;
    if(*p==L'\0')paths.push_back(first);
    else {while(*p){paths.push_back(first+L"\\"+p);p+=wcslen(p)+1;}}
    for(const auto& path:paths)if(std::find(g_send_paths.begin(),g_send_paths.end(),path)==g_send_paths.end())g_send_paths.push_back(path);
    refresh_send_list();
    if(g_file_info)SetWindowTextW(g_file_info,(L"تعداد فایل‌های فهرست: "+std::to_wstring(g_send_paths.size())).c_str());
}
static void refresh_received_list() {
    if(!g_received_list)return;
    ListView_DeleteAllItems(g_received_list);
    for(size_t i=0;i<g_received_paths.size();++i) {
        LVITEMW item={};item.mask=LVIF_TEXT;item.iItem=(int)i;
        std::wstring name=leaf_name(g_received_paths[i]);item.pszText=(LPWSTR)name.c_str();
        ListView_InsertItem(g_received_list,&item);
        const wchar_t* state=L"آماده دانلود";
        ListView_SetItemText(g_received_list,(int)i,1,(LPWSTR)state);
    }
}
static std::wstring pending_folder() {
    return (g_data_dir.empty()?app_file(L"Pending"):g_data_dir+L"\\Pending");
}
static void load_received_files() {
    g_received_paths.clear();
    std::wstring folder=pending_folder();
    std::wstring pattern=folder+L"\\*";
    WIN32_FIND_DATAW data;HANDLE find=FindFirstFileW(pattern.c_str(),&data);
    if(find!=INVALID_HANDLE_VALUE) {
        do {if(!(data.dwFileAttributes&FILE_ATTRIBUTE_DIRECTORY))g_received_paths.push_back(folder+L"\\"+data.cFileName);} while(FindNextFileW(find,&data));
        FindClose(find);
    }
}
static std::wstring available_download_path(const std::wstring& name) {
    std::wstring folder=g_receive_dir.empty()?app_file(L"Received"):g_receive_dir;
    std::wstring path=folder+L"\\"+name;
    if(GetFileAttributesW(path.c_str())==INVALID_FILE_ATTRIBUTES)return path;
    for(unsigned i=1;i<10000;++i) {
        std::wstring candidate=folder+L"\\"+std::to_wstring(i)+L"_"+name;
        if(GetFileAttributesW(candidate.c_str())==INVALID_FILE_ATTRIBUTES)return candidate;
    }
    return L"";
}
static void download_selected(HWND h,bool group) {
    if(!g_received_list)return;
    std::vector<size_t> chosen;
    for(int i=0;i<ListView_GetItemCount(g_received_list);++i)
        if(ListView_GetCheckState(g_received_list,i) && (size_t)i<g_received_paths.size())chosen.push_back((size_t)i);
    if(chosen.empty()){MessageBoxW(h,L"ابتدا فایل موردنظر را تیک بزنید.",L"دانلود فایل",MB_OK|MB_ICONINFORMATION);return;}
    if(!group && chosen.size()!=1){MessageBoxW(h,L"برای دانلود تکی، فقط یک فایل را تیک بزنید.",L"دانلود تکی",MB_OK|MB_ICONINFORMATION);return;}
    std::sort(chosen.rbegin(),chosen.rend());
    unsigned done=0;std::wstring failures;
    for(size_t index:chosen) {
        const std::wstring source=g_received_paths[index];
        std::wstring target=available_download_path(leaf_name(source));
        if(target.empty() || !MoveFileExW(source.c_str(),target.c_str(),MOVEFILE_COPY_ALLOWED|MOVEFILE_WRITE_THROUGH)) {
            failures+=leaf_name(source)+L"\n";
            continue;
        }
        append_history(L"دانلود فایل: "+target);
        g_received_paths.erase(g_received_paths.begin()+index);
        ++done;
    }
    refresh_received_list();
    if(failures.empty())set_status((L"دانلود "+std::to_wstring(done)+L" فایل با موفقیت انجام شد.").c_str());
    else MessageBoxW(h,(L"تعداد دانلود موفق: "+std::to_wstring(done)+L"\nفایل‌های ناموفق:\n"+failures).c_str(),L"نتیجه دانلود",MB_OK|MB_ICONWARNING);
}
static void start_send(HWND h,bool all_files=false) {
    if(g_busy)return;std::wstring host;
    if(g_target_hosts.empty()) {
        if(!current_ip(host) || !allowed_target_ip(host)){MessageBoxW(h,L"IP مقصد را کامل و از یکی از دو محدوده مجاز 10.102.62.x یا 10.102.162.x وارد کنید.",L"نشانی مقصد",MB_OK|MB_ICONWARNING);return;}
    } else {
        for(const auto& target:g_target_hosts)if(!allowed_target_ip(target)){MessageBoxW(h,L"یکی از مخاطبان خارج از محدوده مجاز شبکه است.",L"نشانی مقصد",MB_OK|MB_ICONWARNING);return;}
    }
    if(g_key.size()<16){MessageBoxW(h,L"ابتدا کلید مشترک شبکه را در تنظیمات وارد کنید (حداقل ۱۶ نویسه).",L"تنظیمات",MB_OK|MB_ICONWARNING);return;}
    std::vector<std::wstring> paths;
    if(all_files)paths=g_send_paths;
    else if(g_send_list)for(int i=0;i<ListView_GetItemCount(g_send_list);++i)
        if(ListView_GetCheckState(g_send_list,i) && (size_t)i<g_send_paths.size())paths.push_back(g_send_paths[(size_t)i]);
    if(paths.empty()){MessageBoxW(h,L"برای ارسال، یک یا چند فایل را در فهرست تیک بزنید.",L"ارسال فایل",MB_OK|MB_ICONINFORMATION);return;}
    SendTask* t=new SendTask();t->hwnd=h;t->hosts=g_target_hosts.empty()?std::vector<std::wstring>{host}:g_target_hosts;t->paths=paths;t->key=utf8(g_key);t->port=g_port;
    if(t->key.empty()){delete t;return;}
    g_busy=true;EnableWindow(GetDlgItem(h,ID_SEND),FALSE);EnableWindow(GetDlgItem(h,ID_SEND_ALL),FALSE);
    set_status(L"در حال اتصال و ارسال فایل‌های انتخاب‌شده...");
    if(g_progress) SendMessageW(g_progress,PBM_SETPOS,0,0);
    uintptr_t th=_beginthreadex(nullptr,0,send_worker,t,0,nullptr);
    if(!th){delete t;g_busy=false;EnableWindow(GetDlgItem(h,ID_SEND),TRUE);EnableWindow(GetDlgItem(h,ID_SEND_ALL),TRUE);set_status(L"شروع ارسال ناموفق بود.");}
    else CloseHandle((HANDLE)th);
}
static void start_receive(HWND h) {
    if(g_receiving)return;
    if(g_key.size()<16){MessageBoxW(h,L"ابتدا کلید مشترک شبکه را در تنظیمات وارد کنید.",L"تنظیمات",MB_OK|MB_ICONWARNING);return;}
    std::wstring final_folder=g_receive_dir.empty()?app_file(L"Received"):g_receive_dir;CreateDirectoryW(final_folder.c_str(),nullptr);
    std::wstring folder=pending_folder();CreateDirectoryW(folder.c_str(),nullptr);SetFileAttributesW(folder.c_str(),FILE_ATTRIBUTE_HIDDEN);
    ReceiveTask* t=new ReceiveTask();t->hwnd=h;t->folder=folder;t->key=utf8(g_key);t->allowed=utf8(g_allowed_senders);t->port=g_port;
    InterlockedExchange(&g_stop_receive,0);
    if(g_pending_info)SetWindowTextW(g_pending_info,L"فایل‌های رسیده پس از تکمیل، اینجا برای دانلود نمایش داده می‌شوند.");
    g_receiving=true;
    set_status(L"دریافت فعال است؛ منتظر فایل...");
    uintptr_t th=_beginthreadex(nullptr,0,receive_worker,t,0,nullptr);
    if(!th){delete t;g_receiving=false;set_status(L"شروع دریافت ناموفق بود.");}
    else CloseHandle((HANDLE)th);
}
static void refresh_book(HWND h) {
    HWND list=GetDlgItem(h,ID_CONTACTS);ListView_DeleteAllItems(list);
    for(size_t i=0;i<g_contacts.size();++i){LVITEMW item={};item.mask=LVIF_TEXT;item.iItem=(int)i;item.pszText=(LPWSTR)g_contacts[i].name.c_str();ListView_InsertItem(list,&item);ListView_SetItemText(list,(int)i,1,(LPWSTR)g_contacts[i].ip.c_str());}
}
static LRESULT CALLBACK BookProc(HWND h,UINT m,WPARAM w,LPARAM l) {
    switch(m) {
    case WM_CREATE: {
        g_popup_bg=CreateSolidBrush(RGB(242,247,252));g_popup_white=CreateSolidBrush(RGB(255,255,255));
        g_popup_font=CreateFontW(17,0,0,0,FW_MEDIUM,FALSE,FALSE,FALSE,DEFAULT_CHARSET,OUT_DEFAULT_PRECIS,CLIP_DEFAULT_PRECIS,CLEARTYPE_QUALITY,DEFAULT_PITCH,L"Segoe UI");
        label(h,L"مخاطبان را با تیک کنار هر IP انتخاب کنید",95,12,355,28);
        HWND contacts=CreateWindowExW(WS_EX_CLIENTEDGE,WC_LISTVIEWW,L"",WS_CHILD|WS_VISIBLE|WS_TABSTOP|LVS_REPORT|LVS_SINGLESEL|LVS_SHOWSELALWAYS,
            25,48,410,175,h,(HMENU)ID_CONTACTS,nullptr,nullptr);
        ListView_SetExtendedListViewStyle(contacts,LVS_EX_CHECKBOXES|LVS_EX_FULLROWSELECT|LVS_EX_DOUBLEBUFFER);
        LVCOLUMNW col={};col.mask=LVCF_TEXT|LVCF_WIDTH;col.pszText=(LPWSTR)L"نام مخاطب";col.cx=205;ListView_InsertColumn(contacts,0,&col);col.pszText=(LPWSTR)L"IP";col.cx=180;ListView_InsertColumn(contacts,1,&col);
        label(h,L"نام همکار",365,235,80,24);
        CreateWindowExW(WS_EX_CLIENTEDGE,L"EDIT",L"",WS_CHILD|WS_VISIBLE|ES_AUTOHSCROLL,
            245,263,200,28,h,(HMENU)ID_NAME,nullptr,nullptr);
        label(h,L"IP همکار",145,235,80,24);
        CreateWindowExW(WS_EX_CLIENTEDGE,L"EDIT",L"",WS_CHILD|WS_VISIBLE|ES_AUTOHSCROLL,
            25,263,200,28,h,(HMENU)ID_CONTACT_IP,nullptr,nullptr);
        CreateWindowExW(0,L"BUTTON",L"افزودن",WS_CHILD|WS_VISIBLE|BS_OWNERDRAW,335,310,110,34,h,(HMENU)ID_ADD,nullptr,nullptr);
        CreateWindowExW(0,L"BUTTON",L"حذف",WS_CHILD|WS_VISIBLE|BS_OWNERDRAW,205,310,110,34,h,(HMENU)ID_DELETE,nullptr,nullptr);
        CreateWindowExW(0,L"BUTTON",L"انتخاب مقصد",WS_CHILD|WS_VISIBLE|BS_OWNERDRAW,25,310,160,34,h,(HMENU)ID_USE,nullptr,nullptr);
        for(HWND child=GetWindow(h,GW_CHILD);child;child=GetWindow(child,GW_HWNDNEXT))SendMessageW(child,WM_SETFONT,(WPARAM)g_popup_font,TRUE);
        refresh_book(h);return 0;
    }
    case WM_COMMAND:
        if(LOWORD(w)==ID_ADD) {
            std::wstring name=get_text(GetDlgItem(h,ID_NAME)),ip,norm;
            if(name.empty()||!parse_ip(get_text(GetDlgItem(h,ID_CONTACT_IP)),norm)){MessageBoxW(h,L"نام و IP معتبر را وارد کنید.",L"دفترچه",MB_OK|MB_ICONWARNING);return 0;}
            g_contacts.push_back({name,norm});save_contacts();refresh_book(h);SetWindowTextW(GetDlgItem(h,ID_NAME),L"");SetWindowTextW(GetDlgItem(h,ID_CONTACT_IP),L"");return 0;
        }
        if(LOWORD(w)==ID_DELETE) {
            int i=ListView_GetNextItem(GetDlgItem(h,ID_CONTACTS),-1,LVNI_SELECTED);
            if(i>=0&&(size_t)i<g_contacts.size()){g_contacts.erase(g_contacts.begin()+i);save_contacts();refresh_book(h);}return 0;
        }
        if(LOWORD(w)==ID_USE) {
             HWND list=GetDlgItem(h,ID_CONTACTS);
            std::vector<std::wstring> chosen;
            for(int index=0;index<ListView_GetItemCount(list);++index)if(ListView_GetCheckState(list,index) && (size_t)index<g_contacts.size() && allowed_target_ip(g_contacts[(size_t)index].ip))chosen.push_back(g_contacts[(size_t)index].ip);
            if(chosen.empty()){MessageBoxW(h,L"مخاطب انتخاب‌شده IP مجاز ندارد.",L"دفترچه مخاطبان",MB_OK|MB_ICONWARNING);return 0;}
            set_ip(chosen.front());
            g_target_hosts=chosen;
            if(g_targets_info){std::wstring display=L"مقصدهای انتخاب‌شده: ";for(size_t i=0;i<chosen.size();++i){if(i)display+=L"  |  ";display+=chosen[i];}SetWindowTextW(g_targets_info,display.c_str());}
            DestroyWindow(h);g_book=nullptr;return 0;
        }
        return 0;
    case WM_DRAWITEM:{DRAWITEMSTRUCT* d=(DRAWITEMSTRUCT*)l;if(d&&d->CtlType==ODT_BUTTON){COLORREF color=RGB(56,112,190);if(d->CtlID==ID_ADD||d->CtlID==ID_SAVE_KEY)color=RGB(0,145,130);else if(d->CtlID==ID_DELETE)color=RGB(205,83,91);else if(d->CtlID==ID_BROWSE_FOLDER)color=RGB(116,92,170);else if(d->CtlID==IDOK)color=RGB(105,125,145);HBRUSH b=CreateSolidBrush(color);FillRect(d->hDC,&d->rcItem,b);DeleteObject(b);SetBkMode(d->hDC,TRANSPARENT);SetTextColor(d->hDC,RGB(255,255,255));HFONT old=(HFONT)SelectObject(d->hDC,g_popup_font);wchar_t cap[128]={};GetWindowTextW(d->hwndItem,cap,128);DrawTextW(d->hDC,cap,-1,&d->rcItem,DT_CENTER|DT_VCENTER|DT_SINGLELINE);SelectObject(d->hDC,old);return TRUE;}break;}
    case WM_CTLCOLORSTATIC:case WM_CTLCOLORBTN:{HDC dc=(HDC)w;SetTextColor(dc,RGB(35,55,78));SetBkColor(dc,RGB(242,247,252));return (LRESULT)g_popup_bg;}
    case WM_CTLCOLOREDIT:case WM_CTLCOLORLISTBOX:{HDC dc=(HDC)w;SetTextColor(dc,RGB(30,42,58));SetBkColor(dc,RGB(255,255,255));return (LRESULT)g_popup_white;}
    case WM_ERASEBKGND:{RECT r;GetClientRect(h,&r);FillRect((HDC)w,&r,g_popup_bg);return 1;}
    case WM_CLOSE:DestroyWindow(h);g_book=nullptr;return 0;
    case WM_DESTROY:if(g_popup_bg)DeleteObject(g_popup_bg);if(g_popup_white)DeleteObject(g_popup_white);if(g_popup_font)DeleteObject(g_popup_font);g_popup_bg=nullptr;g_popup_white=nullptr;g_popup_font=nullptr;return 0;
    }
    return DefWindowProcW(h,m,w,l);
}
static LRESULT CALLBACK SettingsProc(HWND h,UINT m,WPARAM w,LPARAM l) {
    switch(m) {
    case WM_CREATE:
        g_popup_bg=CreateSolidBrush(RGB(242,247,252));g_popup_white=CreateSolidBrush(RGB(255,255,255));
        g_popup_font=CreateFontW(17,0,0,0,FW_MEDIUM,FALSE,FALSE,FALSE,DEFAULT_CHARSET,OUT_DEFAULT_PRECIS,CLIP_DEFAULT_PRECIS,CLEARTYPE_QUALITY,DEFAULT_PITCH,L"Segoe UI");
        label(h,L"تنظیمات شبکه و دریافت",135,12,280,28);
        label(h,L"پورت TCP",335,48,80,22);
        CreateWindowExW(WS_EX_CLIENTEDGE,L"EDIT",std::to_wstring(g_port).c_str(),WS_CHILD|WS_VISIBLE|WS_TABSTOP|ES_NUMBER|ES_AUTOHSCROLL,285,72,130,27,h,(HMENU)ID_PORT,nullptr,nullptr);
        label(h,L"رمز مشترک شبکه (حداقل ۱۶ نویسه؛ در همه رایانه‌ها یکسان)",55,105,360,22);
        CreateWindowExW(WS_EX_CLIENTEDGE,L"EDIT",g_key.c_str(),WS_CHILD|WS_VISIBLE|WS_TABSTOP|ES_PASSWORD|ES_AUTOHSCROLL,35,130,380,27,h,(HMENU)ID_KEY,nullptr,nullptr);
        label(h,L"پوشه ذخیره فایل‌های دریافتی",220,165,195,22);
        CreateWindowExW(WS_EX_CLIENTEDGE,L"EDIT",g_receive_dir.c_str(),WS_CHILD|WS_VISIBLE|WS_TABSTOP|ES_AUTOHSCROLL,35,190,380,27,h,(HMENU)ID_FOLDER,nullptr,nullptr);
        CreateWindowExW(0,L"BUTTON",L"انتخاب پوشه",WS_CHILD|WS_VISIBLE|WS_TABSTOP|BS_OWNERDRAW,35,222,115,28,h,(HMENU)ID_BROWSE_FOLDER,nullptr,nullptr);
        label(h,L"محدوده IPهای مجاز فرستنده (مثال: 10.102.62.0/24,10.102.162.0/24)",35,255,380,22);
        CreateWindowExW(WS_EX_CLIENTEDGE,L"EDIT",g_allowed_senders.c_str(),WS_CHILD|WS_VISIBLE|WS_TABSTOP|ES_AUTOHSCROLL,35,280,380,27,h,(HMENU)ID_ALLOWED,nullptr,nullptr);
        CreateWindowExW(0,L"BUTTON",L"ذخیره تنظیمات",WS_CHILD|WS_VISIBLE|WS_TABSTOP|BS_OWNERDRAW,245,320,170,32,h,(HMENU)ID_SAVE_KEY,nullptr,nullptr);
        CreateWindowExW(0,L"BUTTON",L"بستن",WS_CHILD|WS_VISIBLE|WS_TABSTOP|BS_OWNERDRAW,35,320,170,32,h,(HMENU)IDOK,nullptr,nullptr);
        label(h,L"این نسخه هنوز TLS ندارد؛ فقط در شبکه داخلی مورد اعتماد استفاده شود.",35,390,380,22);
        for(HWND child=GetWindow(h,GW_CHILD);child;child=GetWindow(child,GW_HWNDNEXT))SendMessageW(child,WM_SETFONT,(WPARAM)g_popup_font,TRUE);
        return 0;
    case WM_COMMAND:
        if(LOWORD(w)==ID_BROWSE_FOLDER) {
            BROWSEINFOW bi={};bi.hwndOwner=h;bi.lpszTitle=L"پوشه دریافت فایل‌ها را انتخاب کنید";bi.ulFlags=BIF_RETURNONLYFSDIRS|BIF_NEWDIALOGSTYLE;
            PIDLIST_ABSOLUTE pid=SHBrowseForFolderW(&bi);
            if(pid){wchar_t path[MAX_PATH]={};if(SHGetPathFromIDListW(pid,path))SetWindowTextW(GetDlgItem(h,ID_FOLDER),path);CoTaskMemFree(pid);}
            return 0;
        }
        if(LOWORD(w)==ID_SAVE_KEY) {
            std::wstring key=get_text(GetDlgItem(h,ID_KEY)),folder=get_text(GetDlgItem(h,ID_FOLDER)),allowed=get_text(GetDlgItem(h,ID_ALLOWED));
            std::wstring port_text=get_text(GetDlgItem(h,ID_PORT));int port=std::wcstol(port_text.c_str(),nullptr,10);
            if(port<1024||port>65535||std::to_wstring(port)!=port_text){MessageBoxW(h,L"پورت باید عددی بین ۱۰۲۴ تا ۶۵۵۳۵ باشد.",L"تنظیمات",MB_OK|MB_ICONWARNING);return 0;}
            if(key.size()<16){MessageBoxW(h,L"رمز مشترک شبکه باید حداقل ۱۶ نویسه باشد.",L"تنظیمات",MB_OK|MB_ICONWARNING);return 0;}
            if(folder.empty()||allowed.empty()){MessageBoxW(h,L"مسیر دریافت و محدوده IP مجاز را وارد کنید.",L"تنظیمات",MB_OK|MB_ICONWARNING);return 0;}
            g_port=(unsigned short)port;g_key=key;g_receive_dir=folder;g_allowed_senders=allowed;
            std::wstring file=app_file(L"HamFile.ini");
            WritePrivateProfileStringW(L"Settings",L"Port",port_text.c_str(),file.c_str());
            WritePrivateProfileStringW(L"Settings",L"SharedKey",g_key.c_str(),file.c_str());
            WritePrivateProfileStringW(L"Settings",L"ReceiveDir",g_receive_dir.c_str(),file.c_str());
            WritePrivateProfileStringW(L"Settings",L"AllowedSenders",g_allowed_senders.c_str(),file.c_str());
            MessageBoxW(h,L"تنظیمات ذخیره شد. برای اعمال تغییرات شبکه و پوشه دریافت، برنامه را یک‌بار ببندید و دوباره اجرا کنید.",L"تنظیمات",MB_OK|MB_ICONINFORMATION);
            DestroyWindow(h);g_settings=nullptr;return 0;
        }
        if(LOWORD(w)==IDOK){DestroyWindow(h);g_settings=nullptr;return 0;}
        return 0;
    case WM_DRAWITEM:{
        DRAWITEMSTRUCT* d=(DRAWITEMSTRUCT*)l;
        if(d && d->CtlType==ODT_BUTTON){
            COLORREF color=RGB(56,112,190);
            if(d->CtlID==ID_SAVE_KEY) color=RGB(0,145,130);
            else if(d->CtlID==ID_BROWSE_FOLDER) color=RGB(116,92,170);
            else if(d->CtlID==IDOK) color=RGB(105,125,145);
            HBRUSH brush=CreateSolidBrush(color);
            FillRect(d->hDC,&d->rcItem,brush);
            DeleteObject(brush);
            SetBkMode(d->hDC,TRANSPARENT);
            SetTextColor(d->hDC,RGB(255,255,255));
            HFONT old=(HFONT)SelectObject(d->hDC,g_popup_font);
            wchar_t caption[128]={};
            GetWindowTextW(d->hwndItem,caption,128);
            DrawTextW(d->hDC,caption,-1,&d->rcItem,DT_CENTER|DT_VCENTER|DT_SINGLELINE);
            SelectObject(d->hDC,old);
            if(d->itemState&ODS_FOCUS) DrawFocusRect(d->hDC,&d->rcItem);
            return TRUE;
        }
        break;
    }
    case WM_CTLCOLORSTATIC:case WM_CTLCOLORBTN:{HDC dc=(HDC)w;SetTextColor(dc,RGB(35,55,78));SetBkColor(dc,RGB(242,247,252));return (LRESULT)g_popup_bg;}
    case WM_CTLCOLOREDIT:{HDC dc=(HDC)w;SetTextColor(dc,RGB(30,42,58));SetBkColor(dc,RGB(255,255,255));return (LRESULT)g_popup_white;}
    case WM_ERASEBKGND:{RECT r;GetClientRect(h,&r);FillRect((HDC)w,&r,g_popup_bg);return 1;}
    case WM_CLOSE:DestroyWindow(h);g_settings=nullptr;return 0;
    case WM_DESTROY:if(g_popup_bg)DeleteObject(g_popup_bg);if(g_popup_white)DeleteObject(g_popup_white);if(g_popup_font)DeleteObject(g_popup_font);g_popup_bg=nullptr;g_popup_white=nullptr;g_popup_font=nullptr;return 0;
    }
    return DefWindowProcW(h,m,w,l);
}
static LRESULT CALLBACK MainProc(HWND h,UINT m,WPARAM w,LPARAM l) {
    switch(m) {
    case WM_CREATE: {
        g_bg=CreateSolidBrush(RGB(242,247,252));g_card=CreateSolidBrush(RGB(255,255,255));
        g_white=CreateSolidBrush(RGB(255,255,255));g_teal=CreateSolidBrush(RGB(0,145,130));g_blue=CreateSolidBrush(RGB(56,112,190));g_clock_brush=CreateSolidBrush(RGB(255,225,92));
        g_ui_font=CreateFontW(17,0,0,0,FW_MEDIUM,FALSE,FALSE,FALSE,DEFAULT_CHARSET,OUT_DEFAULT_PRECIS,CLIP_DEFAULT_PRECIS,CLEARTYPE_QUALITY,DEFAULT_PITCH,L"Segoe UI");
        HFONT f=CreateFontW(15,0,0,0,FW_NORMAL,FALSE,FALSE,FALSE,DEFAULT_CHARSET,OUT_DEFAULT_PRECIS,CLIP_DEFAULT_PRECIS,CLEARTYPE_QUALITY,DEFAULT_PITCH,L"Segoe UI");
        HFONT big=CreateFontW(23,0,0,0,FW_BOLD,FALSE,FALSE,FALSE,DEFAULT_CHARSET,OUT_DEFAULT_PRECIS,CLIP_DEFAULT_PRECIS,CLEARTYPE_QUALITY,DEFAULT_PITCH,L"Segoe UI");
        g_clock_label=CreateWindowExW(0,L"STATIC",L"",WS_CHILD|WS_VISIBLE|SS_LEFT|SS_CENTERIMAGE,25,22,870,32,h,(HMENU)504,nullptr,nullptr);
        HFONT clock_font=CreateFontW(16,0,0,0,FW_BOLD,FALSE,FALSE,FALSE,DEFAULT_CHARSET,OUT_DEFAULT_PRECIS,CLIP_DEFAULT_PRECIS,CLEARTYPE_QUALITY,DEFAULT_PITCH,L"Segoe UI");
        SendMessageW(g_clock_label,WM_SETFONT,(WPARAM)clock_font,TRUE);
        HWND title=CreateWindowExW(0,L"STATIC",L"هم‌فایل",WS_CHILD|WS_VISIBLE|SS_RIGHT|SS_CENTERIMAGE,700,22,175,32,h,(HMENU)505,nullptr,nullptr);
        SendMessageW(title,WM_SETFONT,(WPARAM)big,TRUE);
        update_jalali_clock();SetTimer(h,1,1000,nullptr);
        CreateWindowExW(0,L"STATIC",L"",WS_CHILD|WS_VISIBLE,25,65,870,82,h,(HMENU)500,nullptr,nullptr);
        label(h,L"IP مقصد",790,77,80,22);
        // IP octets must read left-to-right, independent of the Persian RTL layout.
        const int x[4]={440,520,600,680};
        for(int i=0;i<4;++i){
            g_octet[i]=CreateWindowExW(WS_EX_CLIENTEDGE,L"EDIT",L"",WS_CHILD|WS_VISIBLE|WS_TABSTOP|ES_CENTER|ES_NUMBER|ES_AUTOHSCROLL,x[i],104,58,30,h,(HMENU)(INT_PTR)(210+i),nullptr,nullptr);
            SendMessageW(g_octet[i],EM_SETLIMITTEXT,3,0);
            if(i<3){HWND dot=CreateWindowExW(0,L"STATIC",L".",WS_CHILD|WS_VISIBLE|SS_CENTER,x[i]+58,104,22,30,h,nullptr,nullptr,nullptr);SendMessageW(dot,WM_SETFONT,(WPARAM)big,TRUE);}
        }
        HWND book=CreateWindowExW(0,L"BUTTON",L"دفترچه مخاطبان",WS_CHILD|WS_VISIBLE|BS_PUSHBUTTON|BS_OWNERDRAW,245,102,165,34,h,(HMENU)ID_BOOK,nullptr,nullptr);
        g_targets_info=CreateWindowExW(0,L"STATIC",L"مقصدهای انتخاب‌شده: هنوز مخاطبی انتخاب نشده است",WS_CHILD|WS_VISIBLE|SS_LEFT,45,155,820,25,h,nullptr,nullptr,nullptr);
        CreateWindowExW(0,L"STATIC",L"",WS_CHILD|WS_VISIBLE,25,185,420,405,h,(HMENU)501,nullptr,nullptr);
        CreateWindowExW(0,L"STATIC",L"",WS_CHILD|WS_VISIBLE,465,185,430,405,h,(HMENU)502,nullptr,nullptr);
        HWND sendTitle=label(h,L"فهرست فایل‌های ارسالی",255,195,175,25);
        HWND add=CreateWindowExW(0,L"BUTTON",L"افزودن فایل",WS_CHILD|WS_VISIBLE|BS_OWNERDRAW,310,222,115,34,h,(HMENU)ID_ADD_FILES,nullptr,nullptr);
        HWND send=CreateWindowExW(0,L"BUTTON",L"ارسال تکی",WS_CHILD|WS_VISIBLE|BS_OWNERDRAW,180,222,120,34,h,(HMENU)ID_SEND,nullptr,nullptr);
        HWND sendAll=CreateWindowExW(0,L"BUTTON",L"ارسال همه",WS_CHILD|WS_VISIBLE|BS_OWNERDRAW,45,222,125,34,h,(HMENU)ID_SEND_ALL,nullptr,nullptr);
        g_send_list=CreateWindowExW(WS_EX_CLIENTEDGE,WC_LISTVIEWW,L"",WS_CHILD|WS_VISIBLE|WS_TABSTOP|LVS_REPORT|LVS_SHOWSELALWAYS,45,265,380,270,h,(HMENU)ID_CONTACTS,nullptr,nullptr);
        ListView_SetExtendedListViewStyle(g_send_list,LVS_EX_CHECKBOXES|LVS_EX_FULLROWSELECT|LVS_EX_DOUBLEBUFFER);
        LVCOLUMNW col={};col.mask=LVCF_TEXT|LVCF_WIDTH;col.pszText=(LPWSTR)L"نام فایل";col.cx=250;ListView_InsertColumn(g_send_list,0,&col);
        col.pszText=(LPWSTR)L"حجم";col.cx=110;ListView_InsertColumn(g_send_list,1,&col);
        g_file_info=CreateWindowExW(0,L"STATIC",L"برای ارسال، فایل‌ها را اضافه و تیک بزنید.",WS_CHILD|WS_VISIBLE|SS_LEFT,45,545,380,28,h,nullptr,nullptr,nullptr);
        HWND receiveTitle=label(h,L"فهرست دریافت‌ها",760,195,115,25);
        g_pending_info=CreateWindowExW(0,L"STATIC",L"فایل‌های رسیده پس از تکمیل، اینجا برای دانلود نمایش داده می‌شوند.",WS_CHILD|WS_VISIBLE|SS_LEFT,485,222,390,36,h,nullptr,nullptr,nullptr);
        g_received_list=CreateWindowExW(WS_EX_CLIENTEDGE,WC_LISTVIEWW,L"",WS_CHILD|WS_VISIBLE|WS_TABSTOP|LVS_REPORT|LVS_SHOWSELALWAYS,485,265,390,270,h,(HMENU)ID_RECEIVED_LIST,nullptr,nullptr);
        ListView_SetExtendedListViewStyle(g_received_list,LVS_EX_CHECKBOXES|LVS_EX_FULLROWSELECT|LVS_EX_DOUBLEBUFFER);
        col.pszText=(LPWSTR)L"نام فایل";col.cx=210;ListView_InsertColumn(g_received_list,0,&col);
        col.pszText=(LPWSTR)L"وضعیت";col.cx=170;ListView_InsertColumn(g_received_list,1,&col);
        g_download=CreateWindowExW(0,L"BUTTON",L"دانلود تکی",WS_CHILD|WS_VISIBLE|BS_OWNERDRAW,750,545,125,34,h,(HMENU)ID_DOWNLOAD,nullptr,nullptr);
        g_download_group=CreateWindowExW(0,L"BUTTON",L"دانلود گروهی",WS_CHILD|WS_VISIBLE|BS_OWNERDRAW,610,545,130,34,h,(HMENU)ID_DOWNLOAD_GROUP,nullptr,nullptr);
        HWND openFolder=CreateWindowExW(0,L"BUTTON",L"پوشه دریافتی",WS_CHILD|WS_VISIBLE|BS_OWNERDRAW,485,545,115,34,h,(HMENU)ID_OPEN_RECEIVED_FOLDER,nullptr,nullptr);
        g_progress=CreateWindowExW(0,PROGRESS_CLASSW,L"",WS_CHILD|WS_VISIBLE,45,615,830,18,h,nullptr,nullptr,nullptr);
        SendMessageW(g_progress,PBM_SETRANGE32,0,1000);
        g_status=CreateWindowExW(WS_EX_CLIENTEDGE,L"STATIC",L"دریافت خودکار فعال خواهد شد.",WS_CHILD|WS_VISIBLE|SS_LEFT|SS_CENTERIMAGE,45,642,830,34,h,(HMENU)503,nullptr,nullptr);
        HWND history=CreateWindowExW(0,L"BUTTON",L"تاریخچه انتقال‌ها",WS_CHILD|WS_VISIBLE|BS_OWNERDRAW,45,690,170,34,h,(HMENU)ID_HISTORY,nullptr,nullptr);
        HWND gear=CreateWindowExW(0,L"BUTTON",L"تنظیمات",WS_CHILD|WS_VISIBLE|BS_OWNERDRAW,735,690,140,34,h,(HMENU)ID_SETTINGS,nullptr,nullptr);
        HWND creator=label(h,L"سازنده: (M.P)",650,700,190,20);SendMessageW(creator,WM_SETFONT,(WPARAM)f,TRUE);
        HWND controls[]={book,add,send,sendAll,sendTitle,receiveTitle,g_targets_info,g_file_info,g_pending_info,openFolder,history,gear,g_send_list,g_received_list,g_download,g_download_group};
        for(HWND child:controls)if(child)SendMessageW(child,WM_SETFONT,(WPARAM)f,TRUE);
        SendMessageW(title,WM_SETFONT,(WPARAM)big,TRUE);
        for(HWND child=GetWindow(h,GW_CHILD);child;child=GetWindow(child,GW_HWNDNEXT)) {
            wchar_t cls[64]={};GetClassNameW(child,cls,64);
            if(wcscmp(cls,L"Edit")==0)SendMessageW(child,WM_SETFONT,(WPARAM)f,TRUE);
            RECT rc{};GetWindowRect(child,&rc);
            MapWindowPoints(HWND_DESKTOP,h,reinterpret_cast<POINT*>(&rc),2);
            int x=MulDiv(rc.left,93,100), y=MulDiv(rc.top,96,100);
            int w=MulDiv(rc.right-rc.left,93,100), ht=MulDiv(rc.bottom-rc.top,96,100);
            MoveWindow(child,x,y,w,ht,FALSE);
        }
        // Keep the application title above the yellow clock strip and the creator at the lower-right.
        SetWindowPos(title,HWND_TOP,0,0,0,0,SWP_NOMOVE|SWP_NOSIZE|SWP_NOACTIVATE);
        MoveWindow(creator,650,700,190,20,FALSE);
        load_received_files();refresh_received_list();
        return 0;
    }
    case WM_COMMAND:
        if(LOWORD(w)==ID_ADD_FILES){add_files(h);return 0;}
        if(LOWORD(w)==ID_SEND){start_send(h,false);return 0;}
        if(LOWORD(w)==ID_SEND_ALL){start_send(h,true);return 0;}
        if(LOWORD(w)==ID_OPEN_RECEIVED_FOLDER){std::wstring folder=g_receive_dir.empty()?app_file(L"Received"):g_receive_dir;ShellExecuteW(h,L"open",folder.c_str(),nullptr,nullptr,SW_SHOWNORMAL);return 0;}
        if(HIWORD(w)==EN_CHANGE && (LOWORD(w)>=210 && LOWORD(w)<=213)){g_target_hosts.clear();if(g_targets_info)SetWindowTextW(g_targets_info,L"مقصد دستی: IP واردشده");return 0;}
        if(LOWORD(w)==ID_OPEN_FOLDER){std::wstring folder=g_receive_dir.empty()?app_file(L"Received"):g_receive_dir;CreateDirectoryW(folder.c_str(),nullptr);ShellExecuteW(h,L"open",folder.c_str(),nullptr,nullptr,SW_SHOWNORMAL);return 0;}
        if(LOWORD(w)==ID_HISTORY){std::wstring path=app_file(L"history.log");HANDLE f=CreateFileW(path.c_str(),GENERIC_WRITE,FILE_SHARE_READ|FILE_SHARE_WRITE,nullptr,OPEN_ALWAYS,FILE_ATTRIBUTE_NORMAL,nullptr);if(f!=INVALID_HANDLE_VALUE)CloseHandle(f);ShellExecuteW(h,L"open",path.c_str(),nullptr,nullptr,SW_SHOWNORMAL);return 0;}
        if(LOWORD(w)==ID_DOWNLOAD){download_selected(h,false);return 0;}
        if(LOWORD(w)==ID_DOWNLOAD_GROUP){download_selected(h,true);return 0;}
        if(LOWORD(w)==ID_BOOK){
            if(!g_book){g_book=CreateWindowExW(WS_EX_DLGMODALFRAME,BOOK_CLASS,L"دفترچه IP",WS_OVERLAPPED|WS_CAPTION|WS_SYSMENU,
                CW_USEDEFAULT,CW_USEDEFAULT,475,400,h,nullptr,GetModuleHandleW(nullptr),nullptr);ShowWindow(g_book,SW_SHOW);}
            return 0;
        }
        if(LOWORD(w)==ID_SETTINGS){
            if(!g_settings){g_settings=CreateWindowExW(WS_EX_DLGMODALFRAME,SETTINGS_CLASS,L"تنظیمات",WS_OVERLAPPED|WS_CAPTION|WS_SYSMENU,
                CW_USEDEFAULT,CW_USEDEFAULT,465,460,h,nullptr,GetModuleHandleW(nullptr),nullptr);ShowWindow(g_settings,SW_SHOW);}
            return 0;
        }
        
        return 0;
    case WM_DRAWITEM:{DRAWITEMSTRUCT* d=(DRAWITEMSTRUCT*)l;if(d && d->CtlType==ODT_BUTTON){COLORREF fill=RGB(56,112,190);if(d->CtlID==ID_SEND||d->CtlID==ID_SEND_ALL)fill=RGB(0,145,130);else if(d->CtlID==ID_BOOK)fill=RGB(235,243,250);else if(d->CtlID==ID_SETTINGS)fill=RGB(242,166,54);else if(d->CtlID==ID_OPEN_FOLDER||d->CtlID==ID_OPEN_RECEIVED_FOLDER)fill=RGB(116,92,170);else if(d->CtlID==ID_HISTORY)fill=RGB(85,125,155);else if(d->CtlID==ID_DOWNLOAD||d->CtlID==ID_DOWNLOAD_GROUP)fill=RGB(0,145,100);else if(d->CtlID==ID_ADD_FILES)fill=RGB(56,112,190);HBRUSH b=CreateSolidBrush(fill);FillRect(d->hDC,&d->rcItem,b);DeleteObject(b);SetBkMode(d->hDC,TRANSPARENT);SetTextColor(d->hDC,d->CtlID==ID_BOOK?RGB(35,75,110):RGB(255,255,255));HFONT old=(HFONT)SelectObject(d->hDC,g_ui_font);wchar_t caption[128]={};GetWindowTextW(d->hwndItem,caption,128);DrawTextW(d->hDC,caption,-1,&d->rcItem,DT_CENTER|DT_VCENTER|DT_SINGLELINE);SelectObject(d->hDC,old);if(d->itemState&ODS_FOCUS)DrawFocusRect(d->hDC,&d->rcItem);return TRUE;}break;}
    case WM_CTLCOLORSTATIC:{
        HDC dc=(HDC)w;HWND c=(HWND)l;SetTextColor(dc,RGB(35,48,65));
         if(GetDlgCtrlID(c)==504||GetDlgCtrlID(c)==505){SetTextColor(dc,GetDlgCtrlID(c)==504?RGB(0,0,0):RGB(35,48,65));SetBkColor(dc,RGB(255,225,92));return (LRESULT)g_clock_brush;}if(GetDlgCtrlID(c)==500||GetDlgCtrlID(c)==501||GetDlgCtrlID(c)==502){SetBkColor(dc,RGB(255,255,255));return (LRESULT)g_card;}if(GetDlgCtrlID(c)==503){SetTextColor(dc,RGB(35,75,110));SetBkColor(dc,RGB(255,255,255));return (LRESULT)g_white;}
        SetBkColor(dc,RGB(246,248,251));return (LRESULT)g_bg;
    }
    case WM_CTLCOLOREDIT:{HDC dc=(HDC)w;SetTextColor(dc,RGB(30,42,58));SetBkColor(dc,RGB(255,255,255));return (LRESULT)g_white;}
    case WM_CTLCOLORBTN:{
        HDC dc=(HDC)w;HWND c=(HWND)l;SetTextColor(dc,RGB(255,255,255));
        if(GetDlgCtrlID(c)==ID_SEND){SetBkColor(dc,RGB(0,145,132));return (LRESULT)g_teal;}
        SetBkColor(dc,RGB(48,112,190));return (LRESULT)g_blue;
    }
    case WM_ERASEBKGND:{RECT r;GetClientRect(h,&r);FillRect((HDC)w,&r,g_bg);return 1;}
    case WM_TIMER: if(w==1) update_jalali_clock(); return 0;
    case WM_DONE:finish(h,(Result*)l);return 0;
    case WM_PROGRESS:{ProgressUpdate* p=(ProgressUpdate*)l;if(p){int v=p->total? (int)(((double)p->sent*1000.0)/(double)p->total):1000;SendMessageW(g_progress,PBM_SETPOS,v,0);delete p;}return 0;}
    case WM_FILE_PENDING:{PendingFile* p=(PendingFile*)l;delete p;return 0;}
    case WM_FILE_RECEIVED:{std::wstring* p=(std::wstring*)l;if(p){if(std::find(g_received_paths.begin(),g_received_paths.end(),*p)==g_received_paths.end())g_received_paths.push_back(*p);refresh_received_list();set_status((L"فایل آماده دانلود است: "+leaf_name(*p)).c_str());SetWindowTextW(g_pending_info,L"فایل جدید دریافت شد؛ برای ذخیره در پوشه اصلی، آن را تیک بزنید و دانلود کنید.");MessageBeep(MB_ICONASTERISK);delete p;}return 0;}
    case WM_DESTROY:
        KillTimer(h,1);
        if(g_bg)DeleteObject(g_bg);if(g_card)DeleteObject(g_card);if(g_white)DeleteObject(g_white);if(g_teal)DeleteObject(g_teal);if(g_blue)DeleteObject(g_blue);if(g_clock_brush)DeleteObject(g_clock_brush);if(g_ui_font)DeleteObject(g_ui_font);
        if(g_approval_event){CloseHandle(g_approval_event);g_approval_event=nullptr;}
        PostQuitMessage(0);return 0;
    }
    return DefWindowProcW(h,m,w,l);
}
int WINAPI wWinMain(HINSTANCE inst,HINSTANCE,PWSTR,int show) {
    INITCOMMONCONTROLSEX ic={sizeof(ic),ICC_PROGRESS_CLASS|ICC_LISTVIEW_CLASSES};InitCommonControlsEx(&ic);
    WNDCLASSW c={};c.hInstance=inst;c.hCursor=LoadCursorW(nullptr,IDC_ARROW);c.hbrBackground=(HBRUSH)(COLOR_WINDOW+1);
    c.lpfnWndProc=MainProc;c.lpszClassName=MAIN_CLASS;if(!RegisterClassW(&c))return 2;
    c.lpfnWndProc=BookProc;c.lpszClassName=BOOK_CLASS;if(!RegisterClassW(&c))return 4;
    c.lpfnWndProc=SettingsProc;c.lpszClassName=SETTINGS_CLASS;if(!RegisterClassW(&c))return 5;
    if(!initialize_storage()) {
        MessageBoxW(nullptr,L"ساخت مسیرهای ذخیره‌سازی برنامه ناموفق بود. دسترسی پوشه‌های کاربر را بررسی کنید.",L"هم‌فایل",MB_OK|MB_ICONERROR);
        return 8;
    }
    load_contacts();load_settings();
    g_approval_event=CreateEventW(nullptr,TRUE,FALSE,nullptr);
    if(!g_approval_event)return 7;
    g_main_window=CreateWindowExW(0,MAIN_CLASS,L"HamFile | هم‌فایل",WS_OVERLAPPED|WS_CAPTION|WS_SYSMENU|WS_MINIMIZEBOX,
        CW_USEDEFAULT,CW_USEDEFAULT,880,760,nullptr,nullptr,inst,nullptr);
    if(!g_main_window)return 6;
    ShowWindow(g_main_window,show);UpdateWindow(g_main_window);
    start_receive(g_main_window);
    MSG msg;while(GetMessageW(&msg,nullptr,0,0)>0){if((g_settings&&IsDialogMessageW(g_settings,&msg))||(g_book&&IsDialogMessageW(g_book,&msg))||IsDialogMessageW(g_main_window,&msg))continue;TranslateMessage(&msg);DispatchMessageW(&msg);}return (int)msg.wParam;
}
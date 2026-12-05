#define WIN32_LEAN_AND_MEAN
#define NOMINMAX
#include <windows.h>
#include <winsock2.h>
#include <ws2tcpip.h>
#include <bcrypt.h>
#include <vector>
#include <string>
#include <cstdint>
#include <cstdio>
#include <cstring>
#include <cstdlib>
#include <algorithm>
#include "transfer.h"

#pragma comment(lib, "ws2_32.lib")
#pragma comment(lib, "bcrypt.lib")

namespace hamfile {
namespace {
    const unsigned short DEFAULT_PORT = 45872;
    const size_t CHUNK_SIZE = 64 * 1024;
    const unsigned char MAGIC[4] = { 'H', 'M', 'F', '1' };

    struct WsaSession {
        bool ok;
        WsaSession() { WSADATA d; ok = (WSAStartup(MAKEWORD(2,2), &d) == 0); }
        ~WsaSession() { if (ok) WSACleanup(); }
    };

    struct Socket {
        SOCKET value;
        explicit Socket(SOCKET s = INVALID_SOCKET) : value(s) {}
        ~Socket() { if (value != INVALID_SOCKET) closesocket(value); }
        Socket(const Socket&) = delete;
        Socket& operator=(const Socket&) = delete;
    };

    void put32(unsigned char* p, uint32_t v) {
        p[0]=(unsigned char)(v>>24); p[1]=(unsigned char)(v>>16);
        p[2]=(unsigned char)(v>>8); p[3]=(unsigned char)v;
    }
    uint32_t get32(const unsigned char* p) {
        return ((uint32_t)p[0]<<24)|((uint32_t)p[1]<<16)|((uint32_t)p[2]<<8)|p[3];
    }
    void put64(unsigned char* p, uint64_t v) {
        for (int i=7;i>=0;--i) { p[i]=(unsigned char)(v&255); v>>=8; }
    }
    uint64_t get64(const unsigned char* p) {
        uint64_t v=0; for(int i=0;i<8;++i) v=(v<<8)|p[i]; return v;
    }

    bool send_all(SOCKET s, const unsigned char* p, size_t n) {
        while(n) {
            int part = send(s, reinterpret_cast<const char*>(p),
                            (int)std::min(n, (size_t)0x7fffffff), 0);
            if(part <= 0) return false;
            p += part; n -= (size_t)part;
        }
        return true;
    }
    bool recv_all(SOCKET s, unsigned char* p, size_t n) {
        while(n) {
            int part = recv(s, reinterpret_cast<char*>(p),
                            (int)std::min(n, (size_t)0x7fffffff), 0);
            if(part <= 0) return false;
            p += part; n -= (size_t)part;
        }
        return true;
    }

    bool sha256_file(const std::wstring& path, unsigned char digest[32], uint64_t& size) {
        HANDLE file = CreateFileW(path.c_str(), GENERIC_READ, FILE_SHARE_READ, nullptr,
                                  OPEN_EXISTING, FILE_ATTRIBUTE_NORMAL, nullptr);
        if(file == INVALID_HANDLE_VALUE) return false;
        LARGE_INTEGER length;
        if(!GetFileSizeEx(file, &length) || length.QuadPart < 0) { CloseHandle(file); return false; }
        size = (uint64_t)length.QuadPart;

        BCRYPT_ALG_HANDLE alg = nullptr;
        BCRYPT_HASH_HANDLE hash = nullptr;
        DWORD object_size=0, got=0;
        std::vector<unsigned char> object;
        bool ok = BCryptOpenAlgorithmProvider(&alg, BCRYPT_SHA256_ALGORITHM, nullptr, 0) >= 0 &&
                  BCryptGetProperty(alg, BCRYPT_OBJECT_LENGTH, (PUCHAR)&object_size,
                                    sizeof(object_size), &got, 0) >= 0;
        if(ok) { object.resize(object_size); ok = BCryptCreateHash(alg, &hash, object.data(),
                                  object_size, nullptr, 0, 0) >= 0; }
        unsigned char buffer[CHUNK_SIZE];
        DWORD read_count=0;
        while(ok && ReadFile(file, buffer, (DWORD)sizeof(buffer), &read_count, nullptr) && read_count)
            ok = BCryptHashData(hash, buffer, read_count, 0) >= 0;
        if(ok) ok = BCryptFinishHash(hash, digest, 32, 0) >= 0;
        if(hash) BCryptDestroyHash(hash);
        if(alg) BCryptCloseAlgorithmProvider(alg, 0);
        CloseHandle(file);
        return ok;
    }

    bool hmac_header(const unsigned char* data, ULONG length, const std::string& key,
                     unsigned char mac[32]) {
        BCRYPT_ALG_HANDLE alg=nullptr; BCRYPT_HASH_HANDLE hash=nullptr;
        DWORD object_size=0, got=0;
        std::vector<unsigned char> object;
        bool ok = BCryptOpenAlgorithmProvider(&alg, BCRYPT_SHA256_ALGORITHM, nullptr,
                         BCRYPT_ALG_HANDLE_HMAC_FLAG) >= 0 &&
                  BCryptGetProperty(alg, BCRYPT_OBJECT_LENGTH, (PUCHAR)&object_size,
                         sizeof(object_size), &got, 0) >= 0;
        if(ok) { object.resize(object_size); ok = BCryptCreateHash(alg, &hash, object.data(),
                         object_size, (PUCHAR)key.data(), (ULONG)key.size(), 0) >= 0; }
        if(ok) ok = BCryptHashData(hash, (PUCHAR)data, length, 0) >= 0;
        if(ok) ok = BCryptFinishHash(hash, mac, 32, 0) >= 0;
        if(hash) BCryptDestroyHash(hash);
        if(alg) BCryptCloseAlgorithmProvider(alg, 0);
        return ok;
    }

    bool equal_constant_time(const unsigned char* a, const unsigned char* b, size_t n) {
        unsigned char diff=0; for(size_t i=0;i<n;++i) diff |= (unsigned char)(a[i]^b[i]);
        return diff==0;
    }

    std::string filename_utf8(const std::wstring& path) {
        size_t pos=path.find_last_of(L"\\/");
        std::wstring name = (pos==std::wstring::npos) ? path : path.substr(pos+1);
        int n=WideCharToMultiByte(CP_UTF8, WC_ERR_INVALID_CHARS, name.c_str(), (int)name.size(),
                                  nullptr, 0, nullptr, nullptr);
        if(n<=0 || n>240) return std::string();
        std::string out((size_t)n, '\0');
        if(!WideCharToMultiByte(CP_UTF8, WC_ERR_INVALID_CHARS, name.c_str(), (int)name.size(),
                                &out[0], n, nullptr, nullptr)) return std::string();
        if(out=="." || out==".." || out.find('/')!=std::string::npos ||
           out.find('\\')!=std::string::npos || out.find(':')!=std::string::npos) return std::string();
        return out;
    }

    bool safe_wide_name(const std::string& utf8, std::wstring& name) {
        if(utf8.empty() || utf8.size()>240 || utf8=="." || utf8=="..") return false;
        int n=MultiByteToWideChar(CP_UTF8, MB_ERR_INVALID_CHARS, utf8.data(),
                                  (int)utf8.size(), nullptr, 0);
        if(n<=0) return false;
        name.resize((size_t)n);
        if(!MultiByteToWideChar(CP_UTF8, MB_ERR_INVALID_CHARS, utf8.data(),
                                (int)utf8.size(), &name[0], n)) return false;
        for(wchar_t c:name) if(c==L'/' || c==L'\\' || c==L':' || c<32) return false;
        return true;
    }

    bool make_dirs(const std::wstring& folder) {
        if(CreateDirectoryW(folder.c_str(), nullptr)) return true;
        return GetLastError()==ERROR_ALREADY_EXISTS;
    }

    bool verify_peer_allowed(const sockaddr_in& peer, const std::string& rules) {
        const unsigned long ip = ntohl(peer.sin_addr.s_addr);
        size_t start=0;
        while(start<rules.size()) {
            size_t end=rules.find(',',start);
            std::string item=rules.substr(start,(end==std::string::npos?rules.size():end)-start);
            while(!item.empty() && (item[0]==' ' || item[0]=='\t')) item.erase(item.begin());
            while(!item.empty() && (item.back()==' ' || item.back()=='\t')) item.pop_back();
            size_t slash=item.find('/');
            std::string address=item.substr(0,slash);
            IN_ADDR parsed_address={};
            bool valid=!address.empty() && InetPtonA(AF_INET,address.c_str(),&parsed_address)==1;
            unsigned long network=ntohl(parsed_address.S_un.S_addr);
            unsigned long bits=32;
            if(slash!=std::string::npos) {
                const char* prefix=item.c_str()+slash+1;
                char* tail=nullptr;
                unsigned long parsed=std::strtoul(prefix,&tail,10);
                if(tail==prefix || !tail || *tail!='\0' || parsed>32) valid=false;
                else bits=parsed;
            }
            if(valid) {
                unsigned long mask=bits==0?0UL:(0xFFFFFFFFUL<<(32-bits));
                if((ip&mask)==(network&mask)) return true;
            }
            if(end==std::string::npos) break;
            start=end+1;
        }
        return false;
    }
}

bool send_file(const std::wstring& host, unsigned short port,
               const std::wstring& file_path, const std::string& shared_key,
               std::wstring& error,
               const std::function<void(uint64_t, uint64_t)>& progress) {
    error.clear();
    if(shared_key.size()<16 || shared_key.size()>1024) { error=L"کلید مشترک باید حداقل ۱۶ نویسه باشد."; return false; }
    unsigned char digest[32]; uint64_t file_size=0;
    if(!sha256_file(file_path,digest,file_size)) { error=L"خواندن فایل یا محاسبه SHA-256 ناموفق بود."; return false; }
    std::string name=filename_utf8(file_path);
    if(name.empty()) { error=L"نام فایل معتبر نیست یا بیش از حد طولانی است."; return false; }

    WsaSession wsa; if(!wsa.ok) { error=L"راه‌اندازی شبکه ویندوز ناموفق بود."; return false; }
    addrinfo hints={}; hints.ai_family=AF_INET; hints.ai_socktype=SOCK_STREAM; hints.ai_protocol=IPPROTO_TCP;
    addrinfo* result=nullptr;
    std::string host8;
    int hn=WideCharToMultiByte(CP_UTF8,0,host.c_str(),-1,nullptr,0,nullptr,nullptr);
    if(hn<=1) { error=L"نشانی مقصد معتبر نیست."; return false; }
    host8.resize((size_t)hn);
    if(!WideCharToMultiByte(CP_UTF8,0,host.c_str(),-1,&host8[0],hn,nullptr,nullptr)) {
        error=L"تبدیل نشانی مقصد ناموفق بود."; return false;
    }
    host8.resize((size_t)hn-1);
    char port_text[8]; _snprintf_s(port_text,sizeof(port_text),_TRUNCATE,"%u",port?port:DEFAULT_PORT);
    if(getaddrinfo(host8.c_str(),port_text,&hints,&result)!=0 || !result) { error=L"نشانی مقصد پیدا نشد."; return false; }
    Socket sock(socket(AF_INET,SOCK_STREAM,IPPROTO_TCP));
    bool connected = sock.value!=INVALID_SOCKET && connect(sock.value,result->ai_addr,(int)result->ai_addrlen)==0;
    freeaddrinfo(result);
    if(!connected) { error=L"اتصال به مقصد برقرار نشد."; return false; }

    std::vector<unsigned char> packet(48+name.size());
    memcpy(packet.data(),MAGIC,4); put32(packet.data()+4,(uint32_t)name.size());
    put64(packet.data()+8,file_size); memcpy(packet.data()+16,digest,32);
    memcpy(packet.data()+48,name.data(),name.size());
    unsigned char mac[32];
    if(!hmac_header(packet.data(),(ULONG)packet.size(),shared_key,mac)) { error=L"محاسبه کد احراز هویت ناموفق بود."; return false; }

    // Header MAC is sent as a separate fixed field after metadata and filename.
    if(!send_all(sock.value,packet.data(),packet.size()) || !send_all(sock.value,mac,32)) {
        error=L"ارسال مشخصات فایل ناموفق بود."; return false;
    }

    unsigned char decision=0;
    if(!recv_all(sock.value,&decision,1) || decision!=1) {
        error=L"دریافت‌کننده دانلود فایل را تأیید نکرد.";
        return false;
    }

    HANDLE file=CreateFileW(file_path.c_str(),GENERIC_READ,FILE_SHARE_READ,nullptr,OPEN_EXISTING,FILE_ATTRIBUTE_NORMAL,nullptr);
    if(file==INVALID_HANDLE_VALUE) { error=L"بازکردن فایل برای ارسال ناموفق بود."; return false; }
    unsigned char buffer[CHUNK_SIZE]; DWORD read_count=0; bool ok=true;
    uint64_t sent=0;
    if(progress) progress(0,file_size);
    while(ok && ReadFile(file,buffer,(DWORD)sizeof(buffer),&read_count,nullptr) && read_count) {
        ok=send_all(sock.value,buffer,read_count);
        if(ok) { sent += read_count; if(progress) progress(sent,file_size); }
    }
    CloseHandle(file);
    unsigned char ack=0;
    if(ok) ok=recv_all(sock.value,&ack,1) && ack==1;
    if(!ok) { error=L"ارسال کامل نشد یا مقصد صحت فایل را تأیید نکرد."; return false; }
    return true;
}

bool receive_one(unsigned short port, const std::wstring& destination_folder,
                 const std::string& shared_key, const std::string& allowed_senders,
                 std::wstring& saved_path, std::wstring& error,
                 const std::function<bool(const std::wstring&, uint64_t, const std::wstring&)>& approve,
                 const std::function<bool()>& cancelled) {
    error.clear(); saved_path.clear();
    if(shared_key.size()<16 || shared_key.size()>1024) { error=L"کلید مشترک باید حداقل ۸ نویسه باشد."; return false; }
    WsaSession wsa; if(!wsa.ok) { error=L"راه‌اندازی شبکه ویندوز ناموفق بود."; return false; }
    Socket listener(socket(AF_INET,SOCK_STREAM,IPPROTO_TCP));
    if(listener.value==INVALID_SOCKET) { error=L"ساخت سوکت ناموفق بود."; return false; }
    BOOL reuse=TRUE; setsockopt(listener.value,SOL_SOCKET,SO_REUSEADDR,(const char*)&reuse,sizeof(reuse));
    sockaddr_in local={}; local.sin_family=AF_INET; local.sin_addr.s_addr=htonl(INADDR_ANY);
    local.sin_port=htons(port?port:DEFAULT_PORT);
    if(bind(listener.value,(sockaddr*)&local,sizeof(local))==SOCKET_ERROR || listen(listener.value,4)==SOCKET_ERROR) {
        error=L"بازکردن پورت دریافت ناموفق بود. احتمالاً پورت اشغال یا توسط فایروال مسدود شده است."; return false;
    }
    fd_set read_set;
    while(cancelled && !cancelled()) {
        FD_ZERO(&read_set);FD_SET(listener.value,&read_set);timeval tv={0,500000};
        int ready=select(0,&read_set,nullptr,nullptr,&tv);
        if(ready==SOCKET_ERROR){error=L"بررسی اتصال ورودی ناموفق بود.";return false;}
        if(ready>0)break;
    }
    if(cancelled && cancelled()){error=L"دریافت متوقف شد.";return false;}
    sockaddr_in peer={}; int peer_len=sizeof(peer);
    Socket client(accept(listener.value,(sockaddr*)&peer,&peer_len));
    if(client.value==INVALID_SOCKET) { error=L"پذیرش اتصال ناموفق بود."; return false; }
    if(!verify_peer_allowed(peer,allowed_senders)) { error=L"نشانی فرستنده در محدوده مجاز نیست."; return false; }

    unsigned char fixed[48], mac[32];
    if(!recv_all(client.value,fixed,sizeof(fixed)) || memcmp(fixed,MAGIC,4)!=0) {
        error=L"درخواست دریافتی معتبر نیست."; return false;
    }
    uint32_t name_len=get32(fixed+4); uint64_t file_size=get64(fixed+8);
    if(name_len==0 || name_len>240 || file_size>0x7FFFFFFFFFFFFFFFULL) {
        error=L"مشخصات فایل خارج از محدوده مجاز است."; return false;
    }
    std::string name8(name_len,'\0');
    if(!recv_all(client.value,(unsigned char*)&name8[0],name_len) || !recv_all(client.value,mac,32)) {
        error=L"دریافت مشخصات فایل ناقص بود."; return false;
    }
    std::vector<unsigned char> authenticated(48+name_len);
    memcpy(authenticated.data(),fixed,48); memcpy(authenticated.data()+48,name8.data(),name_len);
    unsigned char expected[32];
    if(!hmac_header(authenticated.data(),(ULONG)authenticated.size(),shared_key,expected) ||
       !equal_constant_time(mac,expected,32)) {
        error=L"احراز هویت فرستنده ناموفق بود."; return false;
    }
    std::wstring name;
    if(!safe_wide_name(name8,name)) { error=L"نام فایل دریافتی امن نیست."; return false; }
    char peer_text[INET_ADDRSTRLEN]={};
    if(!InetNtopA(AF_INET,(PVOID)&peer.sin_addr,peer_text,sizeof(peer_text))) {
        error=L"خواندن نشانی فرستنده ناموفق بود."; return false;
    }
    int peer_len_w=MultiByteToWideChar(CP_UTF8,0,peer_text,-1,nullptr,0);
    if(peer_len_w<=1) { error=L"تبدیل نشانی فرستنده ناموفق بود."; return false; }
    std::wstring peer_ip((size_t)peer_len_w,L'\0');
    if(!MultiByteToWideChar(CP_UTF8,0,peer_text,-1,&peer_ip[0],peer_len_w)) {
        error=L"تبدیل نشانی فرستنده ناموفق بود."; return false;
    }
    peer_ip.resize((size_t)peer_len_w-1);
    bool accepted=approve && approve(name,file_size,peer_ip) && !(cancelled && cancelled());
    unsigned char decision=accepted?1:0;
    if(!send_all(client.value,&decision,1)) { error=L"پاسخ تأیید دریافت‌کننده ارسال نشد."; return false; }
    if(!accepted) { error=L"دریافت فایل تأیید نشد یا متوقف شد."; return false; }
    if(!make_dirs(destination_folder)) { error=L"ساخت پوشه مقصد ناموفق بود."; return false; }

    std::wstring path=destination_folder;
    if(!path.empty() && path.back()!=L'\\' && path.back()!=L'/') path+=L'\\';
    path+=name;
    // Avoid overwriting existing files.
    if(GetFileAttributesW(path.c_str())!=INVALID_FILE_ATTRIBUTES) {
        path=destination_folder; if(!path.empty() && path.back()!=L'\\' && path.back()!=L'/') path+=L'\\';
        path+=L"received_"; path+=name;
        if(GetFileAttributesW(path.c_str())!=INVALID_FILE_ATTRIBUTES) {
            error=L"فایلی با این نام در پوشه مقصد وجود دارد."; return false;
        }
    }

    HANDLE out=CreateFileW(path.c_str(),GENERIC_WRITE,0,nullptr,CREATE_NEW,FILE_ATTRIBUTE_NORMAL,nullptr);
    if(out==INVALID_HANDLE_VALUE) { error=L"ساخت فایل دریافتی ناموفق بود."; return false; }
    BCRYPT_ALG_HANDLE alg=nullptr; BCRYPT_HASH_HANDLE hash=nullptr;
    DWORD object_size=0,got=0; std::vector<unsigned char> object;
    bool ok=BCryptOpenAlgorithmProvider(&alg,BCRYPT_SHA256_ALGORITHM,nullptr,0)>=0 &&
        BCryptGetProperty(alg,BCRYPT_OBJECT_LENGTH,(PUCHAR)&object_size,sizeof(object_size),&got,0)>=0;
    if(ok) { object.resize(object_size); ok=BCryptCreateHash(alg,&hash,object.data(),object_size,nullptr,0,0)>=0; }
    unsigned char buffer[CHUNK_SIZE]; uint64_t remaining=file_size;
    while(ok && remaining) {
        DWORD take=(DWORD)std::min((uint64_t)sizeof(buffer),remaining);
        if(!recv_all(client.value,buffer,take)) { ok=false; break; }
        DWORD written=0;
        if(!WriteFile(out,buffer,take,&written,nullptr) || written!=take ||
           BCryptHashData(hash,buffer,take,0)<0) { ok=false; break; }
        remaining-=take;
    }
    unsigned char actual[32];
    if(ok) ok=BCryptFinishHash(hash,actual,32,0)>=0 &&
               equal_constant_time(actual,fixed+16,32);
    if(hash) BCryptDestroyHash(hash); if(alg) BCryptCloseAlgorithmProvider(alg,0);
    CloseHandle(out);
    if(!ok) { DeleteFileW(path.c_str()); error=L"فایل ناقص است یا بررسی SHA-256 آن ناموفق بود."; return false; }
    unsigned char ack=1;
    if(!send_all(client.value,&ack,1)) { DeleteFileW(path.c_str()); error=L"تأیید نهایی فایل ارسال نشد."; return false; }
    saved_path=path;
    return true;
}
}

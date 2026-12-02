#pragma once
#include <windows.h>
#include <string>
#include <cstdint>

namespace hamfile {
    // Shared key must be identical on sender and receiver.
    // These blocking functions are intended to run on worker threads, not the UI thread.
    bool send_file(const std::wstring& host, unsigned short port,
                   const std::wstring& file_path, const std::string& shared_key,
                   std::wstring& error);

    bool receive_one(unsigned short port, const std::wstring& destination_folder,
                     const std::string& shared_key, std::wstring& saved_path,
                     std::wstring& error);
}

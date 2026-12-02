#pragma once
#include <windows.h>
#include <string>
#include <cstdint>
#include <functional>

namespace hamfile {
    // Shared key must be identical on sender and receiver.
    // These blocking functions are intended to run on worker threads, not the UI thread.
    bool send_file(const std::wstring& host, unsigned short port,
                   const std::wstring& file_path, const std::string& shared_key,
                   std::wstring& error,
                   const std::function<void(uint64_t, uint64_t)>& progress = {});

    bool receive_one(unsigned short port, const std::wstring& destination_folder,
                     const std::string& shared_key, const std::string& allowed_senders,
                     std::wstring& saved_path,
                     std::wstring& error,
                     const std::function<bool(const std::wstring&, uint64_t, const std::wstring&)>& approve,
                     const std::function<bool()>& cancelled = {});
}

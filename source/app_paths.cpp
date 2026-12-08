#include "app_paths.h"

#include <fstream>
#include <vector>

#ifdef _WIN32
#define WIN32_LEAN_AND_MEAN
#define NOMINMAX
#include <windows.h>
#endif

namespace {

fs::path resolve_executable_directory() {
#ifdef _WIN32
    // Grow the buffer until the path fits — long paths can exceed MAX_PATH.
    std::vector<wchar_t> buffer(MAX_PATH);
    for (int attempt = 0; attempt < 5; ++attempt) {
        const DWORD written =
            GetModuleFileNameW(nullptr, buffer.data(), static_cast<DWORD>(buffer.size()));

        if (written == 0) break;                       // failed outright
        if (written == buffer.size()) {                // truncated — retry bigger
            buffer.resize(buffer.size() * 2);
            continue;
        }

        fs::path exePath(std::wstring(buffer.data(), written));
        fs::path parent = exePath.parent_path();
        if (!parent.empty()) return parent;
        break;
    }
#endif

    // Fallback: behave as before and resolve against the working directory.
    std::error_code ec;
    fs::path cwd = fs::current_path(ec);
    return ec ? fs::path(".") : cwd;
}

}  // namespace

fs::path app_data_dir() {
    static const fs::path dir = resolve_executable_directory();
    return dir;
}

fs::path app_data_path(const std::string &name) {
    return app_data_dir() / name;
}

bool write_file_durably(const fs::path &path, const std::string &text) {
    fs::path temp = path;
    temp += ".tmp";
#ifdef _WIN32
    std::string bytes;
    bytes.reserve(text.size() + text.size() / 32);
    for (const char c : text) {
        if (c == '\n') bytes += '\r';
        bytes += c;
    }

    HANDLE file = CreateFileW(temp.c_str(), GENERIC_WRITE, 0, nullptr, CREATE_ALWAYS,
                              FILE_ATTRIBUTE_NORMAL, nullptr);
    if (file == INVALID_HANDLE_VALUE) return false;
    DWORD written = 0;
    // The flush is the point: without it NTFS can commit the rename before the
    // data, and a power cut leaves a file of zeros under the real name.
    const bool saved = WriteFile(file, bytes.data(), static_cast<DWORD>(bytes.size()),
                                 &written, nullptr) &&
                       written == bytes.size() && FlushFileBuffers(file);
    CloseHandle(file);
    if (saved) {
        for (int attempt = 0; attempt < 50; ++attempt) {
            if (MoveFileExW(temp.c_str(), path.c_str(),
                            MOVEFILE_REPLACE_EXISTING | MOVEFILE_WRITE_THROUGH))
                return true;
            Sleep(20);
        }
    }
    DeleteFileW(temp.c_str());
    return false;
#else
    {
        std::ofstream out(temp, std::ios::trunc);
        if (!(out << text) || !out.flush()) return false;
    }
    std::error_code ec;
    fs::rename(temp, path, ec);
    return !ec;
#endif
}

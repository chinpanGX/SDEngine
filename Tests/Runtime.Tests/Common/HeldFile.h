#pragma once

#include <filesystem>

#include <windows.h>

namespace SDEngine::Tests
{
    // ほかのプロセスがファイルを開いている形を作る。壊すと閉じる。share は FILE_SHARE_ の組み合わせ（0 は共有なし）。
    class HeldFile
    {
      public:
        HeldFile(const std::filesystem::path& path, DWORD share)
            : handle(CreateFileW(path.c_str(), GENERIC_READ, share, nullptr, OPEN_EXISTING, 0, nullptr))
        {
        }

        ~HeldFile()
        {
            if (this->IsOpen())
            {
                CloseHandle(this->handle);
            }
        }

        HeldFile(const HeldFile&) = delete;
        HeldFile& operator=(const HeldFile&) = delete;

        [[nodiscard]] bool IsOpen() const
        {
            return this->handle != INVALID_HANDLE_VALUE;
        }

      private:
        HANDLE handle;
    };
}

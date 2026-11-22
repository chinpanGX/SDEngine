#pragma once

#include <atomic>
#include <chrono>
#include <cstdint>
#include <filesystem>
#include <format>
#include <fstream>
#include <string>
#include <string_view>

#include <windows.h>

namespace SDEngine::Tests
{
    // 一時フォルダを作り、壊すときに中身ごと消す。シェーダの書き換えのテストが、リポジトリのファイルに触らないため。
    class TemporaryDirectory
    {
      public:
        TemporaryDirectory()
        {
            static std::atomic<uint32_t> counter = 0;
            this->path = std::filesystem::temp_directory_path() /
                         std::format("SDEngineTests-{}-{}", GetCurrentProcessId(), counter.fetch_add(1));
            std::filesystem::remove_all(this->path);
            std::filesystem::create_directories(this->path);
        }

        ~TemporaryDirectory()
        {
            std::error_code error;
            std::filesystem::remove_all(this->path, error);
        }

        TemporaryDirectory(const TemporaryDirectory&) = delete;
        TemporaryDirectory& operator=(const TemporaryDirectory&) = delete;

        [[nodiscard]] const std::filesystem::path& GetPath() const noexcept
        {
            return this->path;
        }

      private:
        std::filesystem::path path;
    };

    inline void WriteTextFile(const std::filesystem::path& file, std::string_view text)
    {
        std::ofstream stream(file, std::ios::binary | std::ios::trunc);
        stream.write(text.data(), static_cast<std::streamsize>(text.size()));
    }
}

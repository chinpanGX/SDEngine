#include "pch.h"

#include "RenderHardwareInterface/PixCapture.h"

#include <chrono>
#include <format>
#include <system_error>

#include "Core/Log.h"

namespace SDEngine::RenderHardwareInterface
{
    namespace
    {
        constexpr std::wstring_view CAPTURER_FILE_NAME = L"WinPixGpuCapturer.dll";

        std::optional<std::wstring> ReadEnvironmentVariable(const wchar_t* name)
        {
            std::wstring buffer(MAX_PATH, L'\0');
            const DWORD length = GetEnvironmentVariableW(name, buffer.data(), static_cast<DWORD>(buffer.size()));
            if (length == 0 || length >= buffer.size())
            {
                return std::nullopt;
            }
            buffer.resize(length);
            return buffer;
        }

        // 環境変数 SDENGINE_PIX_ROOT があれば、PIX の探す場所をそこに替える（PIX が無い環境の確かめ。RunTests.bat の
        // SKIP の確認）。
        std::optional<std::filesystem::path> DefaultPixRoot()
        {
            if (const auto override_root = ReadEnvironmentVariable(L"SDENGINE_PIX_ROOT"))
            {
                return std::filesystem::path(*override_root);
            }
            if (const auto program_files = ReadEnvironmentVariable(L"ProgramFiles"))
            {
                return std::filesystem::path(*program_files) / L"Microsoft PIX";
            }
            return std::nullopt;
        }
    }

    std::optional<std::filesystem::path> PixCapture::FindCapturerPath(std::optional<std::filesystem::path> pix_root)
    {
        if (!pix_root)
        {
            pix_root = DefaultPixRoot();
        }
        std::error_code error;
        if (!pix_root || !std::filesystem::is_directory(*pix_root, error))
        {
            return std::nullopt;
        }
        // PIX と同じく、フォルダ名（版）の文字列で一番大きいものを新しいとみなす。
        std::optional<std::filesystem::path> newest_folder;
        std::optional<std::filesystem::path> newest_dll;
        for (const std::filesystem::directory_entry& entry : std::filesystem::directory_iterator(*pix_root, error))
        {
            if (!entry.is_directory(error))
            {
                continue;
            }
            const std::filesystem::path dll = entry.path() / CAPTURER_FILE_NAME;
            if (!std::filesystem::is_regular_file(dll, error))
            {
                continue;
            }
            if (!newest_folder || newest_folder->filename().wstring() <= entry.path().filename().wstring())
            {
                newest_folder = entry.path();
                newest_dll = dll;
            }
        }
        return newest_dll;
    }

    std::filesystem::path PixCapture::MakeCaptureFileName(const std::filesystem::path& directory,
                                                          const std::tm& local_time)
    {
        const std::string stem =
            std::format("{:04}{:02}{:02}-{:02}{:02}{:02}", local_time.tm_year + 1900, local_time.tm_mon + 1,
                        local_time.tm_mday, local_time.tm_hour, local_time.tm_min, local_time.tm_sec);
        std::error_code error;
        std::filesystem::path path = directory / (stem + ".wpix");
        for (uint32_t suffix = 2; std::filesystem::exists(path, error); ++suffix)
        {
            path = directory / std::format("{}-{}.wpix", stem, suffix);
        }
        return path;
    }

    std::filesystem::path PixCapture::MakeCaptureFileName(const std::filesystem::path& directory)
    {
        const std::time_t now = std::chrono::system_clock::to_time_t(std::chrono::system_clock::now());
        std::tm local_time{};
        localtime_s(&local_time, &now);
        return MakeCaptureFileName(directory, local_time);
    }

    bool PixCapture::LoadCapturer(std::optional<std::filesystem::path> pix_root)
    {
        this->available = false;
        const auto path = FindCapturerPath(std::move(pix_root));
        if (!path)
        {
            LogInfo("PIX の WinPixGpuCapturer.dll が見つからないので、キャプチャは使えない");
            return false;
        }
        // PIX の PIXLoadLatestWinPixGpuCapturerLibrary と同じ読み込み方（フルパスと既定の検索先）。
        if (LoadLibraryExW(path->c_str(), nullptr, LOAD_LIBRARY_SEARCH_DEFAULT_DIRS) == nullptr)
        {
            LogWarning(
                std::format("WinPixGpuCapturer.dll を読み込めない: {}（エラー {}）", path->string(), GetLastError()));
            return false;
        }
        LogInfo(std::format("PIX のキャプチャ用 DLL を読み込んだ: {}", path->string()));
        // DLL がビューに重ねる HUD は描画の確認の邪魔なので隠す。失敗してもキャプチャは使える。
        const HRESULT hud_result = PIXSetHUDOptions(PIX_HUD_SHOW_ON_NO_WINDOWS);
        if (SUCCEEDED(hud_result))
        {
            LogInfo("PIX の HUD を隠した");
        }
        else
        {
            LogWarning(std::format("PIX の HUD を隠せない（HRESULT 0x{:08X}）", static_cast<uint32_t>(hud_result)));
        }
        this->available = true;
        return true;
    }

    bool PixCapture::IsAvailable() const noexcept
    {
        return this->available;
    }

    bool PixCapture::RequestCapture(std::filesystem::path path)
    {
        if (!this->available || this->requested_path || this->capturing_path)
        {
            return false;
        }
        this->requested_path = std::move(path);
        return true;
    }

    void PixCapture::OnFrameBegin()
    {
        if (!this->requested_path)
        {
            return;
        }
        std::filesystem::path path = std::move(*this->requested_path);
        this->requested_path.reset();

        std::error_code error;
        std::filesystem::create_directories(path.parent_path(), error);
        // PIX は、ファイル名の文字列を UTF-16 で受ける。
        const std::wstring wide_path = path.wstring();
        PIXCaptureParameters parameters{};
        parameters.GpuCaptureParameters.FileName = wide_path.c_str();
        const HRESULT hr = PIXBeginCapture(PIX_CAPTURE_GPU, &parameters);
        if (FAILED(hr))
        {
            this->result = PixCaptureResult{
                .ok = false,
                .path = std::move(path),
                .error = std::format("PIX のキャプチャを始められない: 0x{:08X}", static_cast<uint32_t>(hr))};
            return;
        }
        this->capturing_path = std::move(path);
    }

    void PixCapture::OnFrameEnd()
    {
        if (!this->capturing_path)
        {
            return;
        }
        std::filesystem::path path = std::move(*this->capturing_path);
        this->capturing_path.reset();

        const HRESULT hr = PIXEndCapture(FALSE);
        PixCaptureResult finished{.ok = true, .path = std::move(path), .error = {}};
        std::error_code error;
        if (FAILED(hr))
        {
            finished.ok = false;
            finished.error = std::format("PIX のキャプチャを終えられない: 0x{:08X}", static_cast<uint32_t>(hr));
        }
        else if (!std::filesystem::exists(finished.path, error) ||
                 std::filesystem::file_size(finished.path, error) == 0)
        {
            finished.ok = false;
            finished.error = "キャプチャのファイルができていない";
        }
        this->result = std::move(finished);
    }

    std::optional<PixCaptureResult> PixCapture::TakeResult()
    {
        std::optional<PixCaptureResult> taken = std::move(this->result);
        this->result.reset();
        return taken;
    }
}

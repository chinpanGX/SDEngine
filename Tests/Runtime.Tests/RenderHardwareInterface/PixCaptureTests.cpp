#include <chrono>
#include <cstdio>
#include <ctime>
#include <filesystem>
#include <fstream>
#include <optional>
#include <string>
#include <vector>

#include <doctest/doctest.h>

#include "Common/ChildProcess.h"
#include "Common/TestFiles.h"
#include "RenderHardwareInterface/PixCapture.h"

namespace
{
    using SDEngine::RenderHardwareInterface::PixCapture;

    void Touch(const std::filesystem::path& path)
    {
        std::filesystem::create_directories(path.parent_path());
        std::ofstream(path, std::ios::binary) << "x";
    }

    std::tm MakeTime(int year, int month, int day, int hour, int minute, int second)
    {
        std::tm time{};
        time.tm_year = year - 1900;
        time.tm_mon = month - 1;
        time.tm_mday = day;
        time.tm_hour = hour;
        time.tm_min = minute;
        time.tm_sec = second;
        return time;
    }
}

TEST_CASE("PixCapture reports unavailable when the capturer is not found")
{
    const std::filesystem::path empty_root = SDEngine::Tests::MakeTemporaryDirectory();
    PixCapture capture;

    CHECK_FALSE(capture.LoadCapturer(empty_root));
    CHECK_FALSE(capture.IsAvailable());
    CHECK_FALSE(capture.RequestCapture(empty_root / "a.wpix"));
    capture.OnFrameBegin();
    capture.OnFrameEnd();
    CHECK_FALSE(capture.TakeResult().has_value());

    std::filesystem::remove_all(empty_root);
}

TEST_CASE("FindCapturerPath takes the newest version folder that has the capturer")
{
    const std::filesystem::path root = SDEngine::Tests::MakeTemporaryDirectory();
    CHECK_FALSE(PixCapture::FindCapturerPath(root).has_value());

    Touch(root / "2400.1" / "WinPixGpuCapturer.dll");
    Touch(root / "2611.19" / "WinPixGpuCapturer.dll");
    // DLL の無い新しい版（インストールの途中など）は選ばない。
    std::filesystem::create_directories(root / "2700.0");

    const auto found = PixCapture::FindCapturerPath(root);
    REQUIRE(found.has_value());
    CHECK(*found == root / "2611.19" / "WinPixGpuCapturer.dll");

    std::filesystem::remove_all(root);
}

TEST_CASE("FindCapturerPath returns nothing when the PIX folder does not exist")
{
    const std::filesystem::path root = SDEngine::Tests::MakeTemporaryDirectory();
    CHECK_FALSE(PixCapture::FindCapturerPath(root / "no-such-folder").has_value());
    std::filesystem::remove_all(root);
}

TEST_CASE("MakeCaptureFileName names the file by local time and adds -2 for the same second")
{
    const std::filesystem::path directory = SDEngine::Tests::MakeTemporaryDirectory();
    const std::tm time = MakeTime(2026, 11, 23, 9, 5, 7);

    const std::filesystem::path first = PixCapture::MakeCaptureFileName(directory, time);
    CHECK(first == directory / "20261123-090507.wpix");

    Touch(first);
    const std::filesystem::path second = PixCapture::MakeCaptureFileName(directory, time);
    CHECK(second == directory / "20261123-090507-2.wpix");

    Touch(second);
    CHECK(PixCapture::MakeCaptureFileName(directory, time) == directory / "20261123-090507-3.wpix");

    std::filesystem::remove_all(directory);
}

// PIX の DLL が要るテストは、テストスイート RequiresPix に入れる。doctest には実行中に SKIP にする仕組みが無いので、
// RunTests.bat が別に実行し、見つからないときに出す PIX-SKIP の行で SKIP と見分ける（PASS に数えない）。
TEST_SUITE("RequiresPix")
{
    // D3D12 のデバイスを作る前に DLL を読む必要があるので、Runtime.exe を子プロセスで動かして確かめる。
    TEST_CASE("PIX capture writes a non-empty .wpix within 10 seconds")
    {
        if (!PixCapture::FindCapturerPath())
        {
            std::fputs("PIX-SKIP: WinPixGpuCapturer.dll was not found\n", stdout);
            return;
        }
        const std::filesystem::path runtime_exe = SDEngine::Tests::RuntimeExePath();
        REQUIRE_MESSAGE(std::filesystem::exists(runtime_exe),
                        "Runtime.exe がまだビルドされていない: " << runtime_exe.string());
        const std::filesystem::path captures = SDEngine::Tests::FindRepositoryRoot() / "Build" / "Captures";
        std::error_code error;
        std::filesystem::create_directories(captures, error);

        const auto start = std::chrono::steady_clock::now();
        const auto start_file_time = std::filesystem::file_time_type::clock::now();
        const std::vector<std::string> arguments = {"--pix", "--scene",       "test_triangle", "--frames",
                                                    "2",     "--pix-capture", "--debug-layer"};
        const auto result = SDEngine::Tests::RunChildProcess(runtime_exe, arguments);
        const auto elapsed = std::chrono::steady_clock::now() - start;
        INFO(result.output);
        REQUIRE(result.exit_code == 0);

        std::optional<std::filesystem::path> capture;
        for (const auto& entry : std::filesystem::directory_iterator(captures, error))
        {
            if (entry.path().extension() == ".wpix" && entry.last_write_time(error) >= start_file_time &&
                (!capture || entry.last_write_time(error) > std::filesystem::last_write_time(*capture, error)))
            {
                capture = entry.path();
            }
        }
        REQUIRE(capture.has_value());
        const uint64_t size = std::filesystem::file_size(*capture, error);
        std::printf("PIX-CAPTURE: %s %llu bytes, %lld ms\n", capture->filename().string().c_str(),
                    static_cast<unsigned long long>(size),
                    static_cast<long long>(std::chrono::duration_cast<std::chrono::milliseconds>(elapsed).count()));
        CHECK(size > 0);
        CHECK(elapsed <= std::chrono::seconds(10));
    }

    // HUD を隠す呼び出しも DLL を読んだ直後に行うので、子プロセスのログで確かめる。見た目は自動では見ない。
    TEST_CASE("PIX HUD is hidden after the capturer is loaded")
    {
        if (!PixCapture::FindCapturerPath())
        {
            std::fputs("PIX-SKIP: WinPixGpuCapturer.dll was not found\n", stdout);
            return;
        }
        const std::filesystem::path runtime_exe = SDEngine::Tests::RuntimeExePath();
        REQUIRE_MESSAGE(std::filesystem::exists(runtime_exe),
                        "Runtime.exe がまだビルドされていない: " << runtime_exe.string());
        const std::vector<std::string> arguments = {"--pix", "--scene", "test_triangle", "--frames", "2"};
        const auto result = SDEngine::Tests::RunChildProcess(runtime_exe, arguments);
        INFO(result.output);
        REQUIRE(result.exit_code == 0);
        CHECK(result.output.find("PIX の HUD を隠した") != std::string::npos);
    }
}

#include <algorithm>
#include <array>
#include <filesystem>
#include <format>
#include <string>
#include <string_view>
#include <vector>

#include <doctest/doctest.h>

#include "Asset/AssetRegistry.h"
#include "Common/AllocationCounter.h"
#include "Common/TemporaryDirectory.h"
#include "Common/TestFiles.h"
#include "Core/Log.h"
#include "Runtime/AnimationLibrary.h"

namespace
{
    using SDEngine::AnimationLibrary;
    using SDEngine::AssetRef;
    using SDEngine::Asset::AssetGuid;
    using namespace SDEngine::Tests;

    constexpr std::string_view CONTROLLER_GUID = "11111111111111111111111111111111";
    constexpr std::string_view CONTROLLER_PATH = "Assets/C.controller";

    std::string Replace(std::string text, std::string_view from, std::string_view to)
    {
        const size_t position = text.find(from);
        REQUIRE(position != std::string::npos);
        return text.replace(position, from.size(), to);
    }

    std::string Sample()
    {
        return ReadAllBytes(FindRepositoryRoot() / "Tests" / "Data" / "AnimatorController" /
                            "editor_sample.controller");
    }

    class AnimationLogCapture
    {
      public:
        AnimationLogCapture()
        {
            this->handle = SDEngine::AddLogSink([this](const SDEngine::LogEntry& entry) {
                if (entry.category == "Animation")
                {
                    (entry.level == SDEngine::LogLevel::Error ? this->errors : this->warnings).push_back(entry.message);
                }
            });
        }

        ~AnimationLogCapture()
        {
            SDEngine::RemoveLogSink(this->handle);
        }

        AnimationLogCapture(const AnimationLogCapture&) = delete;
        AnimationLogCapture& operator=(const AnimationLogCapture&) = delete;

        std::vector<std::string> warnings;
        std::vector<std::string> errors;

      private:
        SDEngine::LogSinkHandle handle = 0;
    };

    // Controller を 1 つ置いた一時のプロジェクト。
    struct ControllerProject
    {
        explicit ControllerProject(const std::string& text = Sample())
            : library(this->registry, this->directory.GetPath())
        {
            std::filesystem::create_directories(this->directory.GetPath() / "Assets");
            this->Write(text);
            WriteTextFile(this->directory.GetPath() / (std::string(CONTROLLER_PATH) + ".meta"),
                          std::format("fileFormatVersion: 2\nguid: {}\nNativeFormatImporter:\n"
                                      "  mainObjectFileID: 9100000\n",
                                      CONTROLLER_GUID));
            this->registry.Scan(this->directory.GetPath());
        }

        void Write(const std::string& text) const
        {
            WriteTextFile(this->directory.GetPath() / CONTROLLER_PATH, text);
        }

        void Update()
        {
            const std::array changed = {*AssetGuid::Parse(CONTROLLER_GUID)};
            this->library.Update(changed);
        }

        TemporaryDirectory directory;
        SDEngine::Asset::AssetRegistry registry;
        AnimationLibrary library;
        AssetRef reference{.guid = *SDEngine::Guid::Parse(CONTROLLER_GUID), .file_id = 9100000};
    };
}

TEST_CASE("animation library: a motion that is not a vrma warns once")
{
    // Unity の .anim は、GUID の表に載らない。
    ControllerProject project(Replace(Sample(), "guid: 68bb6de3db5149dc809d45131de36360, type: 3",
                                      "guid: 22222222222222222222222222222222, type: 2"));
    WriteTextFile(project.directory.GetPath() / "Assets" / "Idle.anim", "AnimationClip:\n");
    WriteTextFile(project.directory.GetPath() / "Assets" / "Idle.anim.meta",
                  "fileFormatVersion: 2\nguid: 22222222222222222222222222222222\nNativeFormatImporter:\n");
    project.registry.Scan(project.directory.GetPath());
    const AnimationLogCapture log;

    const auto controller = project.library.FindController(project.reference);
    REQUIRE(controller != nullptr);
    for (int32_t count = 0; count < 3; ++count)
    {
        CHECK(project.library.FindClip(controller->states.at(0).motion) == nullptr);
    }

    CHECK(log.warnings.size() == 1);
    CHECK(log.errors.empty());
}

TEST_CASE("animation library: an unknown controller warns once")
{
    ControllerProject project;
    const AnimationLogCapture log;

    const AssetRef unknown{.guid = *SDEngine::Guid::Parse("33333333333333333333333333333333"), .file_id = 9100000};
    CHECK(project.library.FindController(unknown) == nullptr);
    CHECK(project.library.FindController(unknown) == nullptr);
    CHECK(project.library.FindController(AssetRef{}) == nullptr);

    CHECK(log.warnings.size() == 1);
}

TEST_CASE("animation library: changed content gives a new controller")
{
    ControllerProject project;
    const auto before = project.library.FindController(project.reference);
    REQUIRE(before != nullptr);

    project.Write(Replace(Sample(), "  m_Speed: 1\n", "  m_Speed: 2\n"));
    CHECK(project.library.FindController(project.reference) == before);
    project.Update();

    const auto after = project.library.FindController(project.reference);
    REQUIRE(after != nullptr);
    CHECK(after != before);
    CHECK(after->states.at(0).speed == 2.0f);
    CHECK(before->states.at(0).speed == 1.0f);
}

TEST_CASE("animation library: moving a box keeps the controller")
{
    ControllerProject project;
    const auto before = project.library.FindController(project.reference);
    REQUIRE(before != nullptr);

    project.Write(Replace(Sample(), "{x: 300, y: 100, z: 0}", "{x: 320, y: 140, z: 0}"));
    project.Update();

    CHECK(project.library.FindController(project.reference) == before);
}

TEST_CASE("animation library: broken content keeps the last controller")
{
    ControllerProject project;
    const auto before = project.library.FindController(project.reference);
    REQUIRE(before != nullptr);
    const AnimationLogCapture log;

    // 区切りの行は 3 行目。
    project.Write(Replace(Sample(), "  m_Speed: 1\n", "  m_Speed: abc\n"));
    project.Update();

    CHECK(project.library.FindController(project.reference) == before);
    REQUIRE(log.errors.size() == 1);
    CHECK(log.errors[0].starts_with("Assets/C.controller:3: "));

    // 初めから壊れていたものは、直すと使える。
    ControllerProject broken("--- broken\n");
    CHECK(broken.library.FindController(broken.reference) == nullptr);
    broken.Write(Sample());
    broken.Update();
    CHECK(broken.library.FindController(broken.reference) != nullptr);
}

TEST_CASE("animation library: finding again does not allocate")
{
    ControllerProject project;
    REQUIRE(project.library.FindController(project.reference) != nullptr);

    const uint64_t before = GetThreadAllocationCount();
    size_t missing = 0;
    for (int32_t count = 0; count < 1000; ++count)
    {
        missing += project.library.FindController(project.reference) == nullptr ? 1 : 0;
    }
    const uint64_t after = GetThreadAllocationCount();

    CHECK(after == before);
    CHECK(missing == 0);
}

TEST_CASE("animation library: masks are cached and reloaded")
{
    constexpr std::string_view MASK_GUID = "44444444444444444444444444444444";
    constexpr std::string_view ALL_ON = "--- !u!319 &31900000\nAvatarMask:\n  m_Mask: 01000000\n";
    constexpr std::string_view ROOT_OFF = "--- !u!319 &31900000\nAvatarMask:\n  m_Mask: 00000000\n";
    ControllerProject project;
    const std::filesystem::path path = project.directory.GetPath() / "Assets" / "M.mask";
    WriteTextFile(path, std::string(ALL_ON));
    WriteTextFile(path.string() + ".meta",
                  std::format("fileFormatVersion: 2\nguid: {}\nNativeFormatImporter:\n  mainObjectFileID: 31900000\n",
                              MASK_GUID));
    project.registry.Scan(project.directory.GetPath());
    const AssetRef reference{.guid = *SDEngine::Guid::Parse(MASK_GUID), .file_id = 31900000};
    const std::array changed = {*AssetGuid::Parse(MASK_GUID)};
    const AnimationLogCapture log;

    const auto before = project.library.FindMask(reference);
    REQUIRE(before != nullptr);
    CHECK(before->parts[0]);
    WriteTextFile(path, std::string(ROOT_OFF));
    const uint64_t allocations = GetThreadAllocationCount();
    CHECK(project.library.FindMask(reference) == before);
    CHECK(GetThreadAllocationCount() == allocations);

    project.library.UpdateMasks(changed);
    const auto after = project.library.FindMask(reference);
    REQUIRE(after != nullptr);
    CHECK(after != before);
    CHECK_FALSE(after->parts[0]);

    project.library.UpdateMasks(changed);
    CHECK(project.library.FindMask(reference) == after);
    CHECK(log.errors.empty());

    WriteTextFile(path, "--- !u!319 &31900000\nAvatarMask:\n  m_Mask: 012\n");
    project.library.UpdateMasks(changed);
    CHECK(project.library.FindMask(reference) == after);
    CHECK(log.errors.size() == 1);

    CHECK(log.warnings.empty());
    const AssetRef unknown{.guid = *SDEngine::Guid::Parse("33333333333333333333333333333333"), .file_id = 31900000};
    CHECK(project.library.FindMask(unknown) == nullptr);
    CHECK(project.library.FindMask(unknown) == nullptr);
    CHECK(project.library.FindMask(AssetRef{}) == nullptr);
    CHECK(log.warnings.size() == 1);
}

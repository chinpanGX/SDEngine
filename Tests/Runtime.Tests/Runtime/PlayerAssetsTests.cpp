#include <cstdint>
#include <filesystem>
#include <fstream>
#include <initializer_list>
#include <optional>
#include <string>
#include <string_view>

#include <doctest/doctest.h>

#include "Asset/AssetRegistry.h"
#include "Common/TemporaryDirectory.h"
#include "Common/TestData.h"
#include "Core/Log.h"
#include "Runtime/App/PlayerAssets.h"
#include "Runtime/RenderExtractSystem.h"
#include "Scene/Animation/AnimationProvider.h"

namespace
{
    constexpr std::string_view GUID_BLOOM = "5d0e1f2a3b4c4d5e8f9a0b1c2d3e4f70";
    constexpr std::string_view GUID_BROKEN = "0a1b2c3d4e5f4a6b8c7d9e0f1a2b3c4d";
    constexpr std::string_view GUID_UNKNOWN = "ffffffffffffffffffffffffffffffff";

    // 一時フォルダの Assets/ に、読める Profile と壊れた Profile を置いたプロジェクト。
    struct PlayerProject
    {
        PlayerProject()
        {
            const std::filesystem::path settings = this->directory.GetPath() / "Assets" / "Settings";
            std::filesystem::create_directories(settings);
            for (const char* name : {"test_pp_bloom.volumeprofile", "test_pp_bloom.volumeprofile.meta"})
            {
                std::filesystem::copy_file(SDEngine::Tests::TestDataPath(std::string("VolumeProfile/") + name),
                                           settings / name);
            }
            std::ofstream(settings / "broken.volumeprofile", std::ios::binary) << "[broken";
            std::ofstream(settings / "broken.volumeprofile.meta", std::ios::binary)
                << "fileFormatVersion: 2\nguid: " << GUID_BROKEN
                << "\nNativeFormatImporter:\n  mainObjectFileID: 11400000\n";
            this->registry.Scan(this->directory.GetPath());
        }

        SDEngine::Tests::TemporaryDirectory directory;
        SDEngine::Asset::AssetRegistry registry;
    };

    // 生きているあいだに書かれた、text を含む警告を数える。
    struct WarningCounter
    {
        explicit WarningCounter(std::string text)
            : handle(SDEngine::AddLogSink([this, text = std::move(text)](const SDEngine::LogEntry& entry) {
                  this->count +=
                      entry.level == SDEngine::LogLevel::Warning && entry.message.find(text) != std::string::npos ? 1
                                                                                                                  : 0;
              }))
        {
        }

        ~WarningCounter()
        {
            SDEngine::RemoveLogSink(this->handle);
        }

        uint32_t count = 0;
        SDEngine::LogSinkHandle handle;
    };
}

TEST_CASE("プレイヤーは Volume Profile をファイルから引く")
{
    const PlayerProject project;
    const SDEngine::App::PlayerAssets assets(project.registry, project.directory.GetPath());
    const auto& resolve = SDEngine::GetRenderExtractContext().volume_profiles;
    REQUIRE(resolve);
    const auto* first = resolve(GUID_BLOOM);
    CHECK(first != nullptr);
    // 毎フレーム引かれるので、2 回目は読み直さない。
    CHECK(resolve(GUID_BLOOM) == first);
}

TEST_CASE("無い Volume Profile は null を返す")
{
    const PlayerProject project;
    const SDEngine::App::PlayerAssets assets(project.registry, project.directory.GetPath());
    const auto& resolve = SDEngine::GetRenderExtractContext().volume_profiles;
    REQUIRE(resolve);
    const WarningCounter warnings("Volume Profile を読めない: Assets/Settings/broken.volumeprofile");
    CHECK(resolve(GUID_UNKNOWN) == nullptr);
    CHECK(resolve(GUID_BROKEN) == nullptr);
    CHECK(resolve(GUID_BROKEN) == nullptr);
    CHECK(warnings.count == 1);
}

TEST_CASE("PlayerAssets を壊すと、GetAnimationProvider() と volume_profiles が空になる")
{
    const PlayerProject project;
    {
        const SDEngine::App::PlayerAssets assets(project.registry, project.directory.GetPath());
        CHECK(SDEngine::Scene::GetAnimationProvider() != nullptr);
        CHECK(SDEngine::GetRenderExtractContext().volume_profiles);
    }
    CHECK(SDEngine::Scene::GetAnimationProvider() == nullptr);
    CHECK_FALSE(SDEngine::GetRenderExtractContext().volume_profiles);
}

#include <chrono>
#include <cstdint>
#include <filesystem>
#include <fstream>
#include <string>
#include <thread>
#include <vector>

#include <doctest/doctest.h>

#include "Asset/AssetRegistry.h"
#include "Asset/ImageFile.h"
#include "Asset/TextureReloader.h"
#include "Common/TemporaryDirectory.h"

namespace
{
    using SDEngine::Asset::AssetGuid;
    using SDEngine::Asset::AssetRegistry;
    using SDEngine::Asset::ReloadedTexture;
    using SDEngine::Asset::TextureReloader;

    constexpr std::string_view GUID_A = "0123456789abcdef0123456789abcdef";
    constexpr std::string_view GUID_B = "11111111222222223333333344444444";
    constexpr std::string_view TEXTURE_A = "Assets/Textures/A.png";

    std::filesystem::path Full(const std::filesystem::path& root, std::string_view relative)
    {
        return root / std::filesystem::path(std::u8string(relative.begin(), relative.end()));
    }

    void WriteSolidPng(const std::filesystem::path& root, std::string_view relative, uint8_t red)
    {
        const std::vector<uint8_t> pixels = {red, 0, 0, 255, red, 0, 0, 255, red, 0, 0, 255, red, 0, 0, 255};
        std::filesystem::create_directories(Full(root, relative).parent_path());
        REQUIRE(SDEngine::Asset::SaveImagePng(Full(root, relative), pixels, 2, 2).has_value());
    }

    void WriteMeta(const std::filesystem::path& root, std::string_view asset, std::string_view guid)
    {
        SDEngine::Tests::WriteTextFile(Full(root, std::string(asset) + ".meta"),
                                       "fileFormatVersion: 2\nguid: " + std::string(guid) +
                                           "\nTextureImporter:\n  sRGBTexture: 1\n");
    }

    // 5 秒まで Update を繰り返し、何か読み直したら、その一覧を返す。
    std::vector<ReloadedTexture> WaitForReload(TextureReloader& reloader)
    {
        const auto deadline = std::chrono::steady_clock::now() + std::chrono::seconds(5);
        while (std::chrono::steady_clock::now() < deadline)
        {
            auto reloaded = reloader.Update();
            if (!reloaded.empty())
            {
                return {std::make_move_iterator(reloaded.begin()), std::make_move_iterator(reloaded.end())};
            }
            std::this_thread::sleep_for(std::chrono::milliseconds(5));
        }
        return {};
    }

    // 変更が届き終えるまで待ってから、Update を 1 回呼ぶ（読み直さないことを確かめるため）。
    size_t CountReloadedAfterQuiet(TextureReloader& reloader)
    {
        std::this_thread::sleep_for(std::chrono::milliseconds(400));
        size_t count = 0;
        for (int32_t attempt = 0; attempt < 5; ++attempt)
        {
            count += reloader.Update().size();
        }
        return count;
    }

    struct Project
    {
        Project()
        {
            WriteSolidPng(this->directory.GetPath(), TEXTURE_A, 10);
            WriteMeta(this->directory.GetPath(), TEXTURE_A, GUID_A);
            this->registry.Scan(this->directory.GetPath());
            auto created = TextureReloader::Create(this->directory.GetPath(), this->registry);
            REQUIRE(created.has_value());
            this->reloader = std::move(*created);
        }

        SDEngine::Tests::TemporaryDirectory directory;
        AssetRegistry registry;
        std::unique_ptr<TextureReloader> reloader;
    };
}

TEST_CASE("TextureReloader reads a rewritten texture again and returns its GUID and pixels")
{
    Project project;
    WriteSolidPng(project.directory.GetPath(), TEXTURE_A, 200);

    const auto reloaded = WaitForReload(*project.reloader);

    REQUIRE(reloaded.size() == 1);
    CHECK(reloaded[0].guid == *AssetGuid::Parse(GUID_A));
    CHECK(reloaded[0].path == TEXTURE_A);
    REQUIRE(reloaded[0].image.mips.size() == 1);
    CHECK(reloaded[0].image.mips[0].pixels[0] == 200);
}

TEST_CASE("TextureReloader skips a write that leaves the content the same")
{
    Project project;
    WriteSolidPng(project.directory.GetPath(), TEXTURE_A, 50);
    REQUIRE(WaitForReload(*project.reloader).size() == 1);

    // 同じ内容をもう一度書く（最終更新時刻だけが変わる）。
    WriteSolidPng(project.directory.GetPath(), TEXTURE_A, 50);

    CHECK(CountReloadedAfterQuiet(*project.reloader) == 0);
    CHECK(project.reloader->GetSkippedCount() >= 1);
    WriteSolidPng(project.directory.GetPath(), TEXTURE_A, 51);
    CHECK(WaitForReload(*project.reloader).size() == 1);
}

TEST_CASE("TextureReloader does not report a file that is not a texture or has no meta")
{
    Project project;
    SDEngine::Tests::WriteTextFile(Full(project.directory.GetPath(), "Assets/Notes.txt"), "memo");
    WriteSolidPng(project.directory.GetPath(), "Assets/Textures/NoMeta.png", 1);

    CHECK(CountReloadedAfterQuiet(*project.reloader) == 0);
}

TEST_CASE("TextureReloader reflects an added meta in the table and reads the texture that was waiting for it")
{
    Project project;
    WriteSolidPng(project.directory.GetPath(), "Assets/Textures/B.png", 77);
    CHECK(CountReloadedAfterQuiet(*project.reloader) == 0);

    WriteMeta(project.directory.GetPath(), "Assets/Textures/B.png", GUID_B);
    const auto reloaded = WaitForReload(*project.reloader);

    CHECK(project.registry.FindPath(GUID_B) == "Assets/Textures/B.png");
    REQUIRE(reloaded.size() == 1);
    CHECK(reloaded[0].guid == *AssetGuid::Parse(GUID_B));
}

TEST_CASE("TextureReloader drops a removed meta from the table")
{
    Project project;
    REQUIRE(project.registry.FindPath(GUID_A).has_value());

    std::filesystem::remove(Full(project.directory.GetPath(), std::string(TEXTURE_A) + ".meta"));
    std::this_thread::sleep_for(std::chrono::milliseconds(300));
    static_cast<void>(project.reloader->Update());

    CHECK_FALSE(project.registry.FindPath(GUID_A).has_value());
}

TEST_CASE("TextureReloader follows a texture moved together with its meta")
{
    Project project;
    const auto& root = project.directory.GetPath();
    std::filesystem::create_directories(Full(root, "Assets/Moved"));
    std::filesystem::rename(Full(root, TEXTURE_A), Full(root, "Assets/Moved/A.png"));
    std::filesystem::rename(Full(root, std::string(TEXTURE_A) + ".meta"), Full(root, "Assets/Moved/A.png.meta"));
    std::this_thread::sleep_for(std::chrono::milliseconds(300));
    static_cast<void>(project.reloader->Update());

    CHECK(project.registry.FindPath(GUID_A) == "Assets/Moved/A.png");
}

namespace
{
    constexpr std::string_view FONT_T = "Assets/Fonts/T.ttf";

    // フォントを置いた一時のプロジェクト。TextureReloader はフォントを開かないので、中身は短い文字列でよい。
    struct FontProject
    {
        explicit FontProject(bool with_font)
        {
            std::filesystem::create_directories(Full(this->directory.GetPath(), "Assets/Fonts"));
            if (with_font)
            {
                SDEngine::Tests::WriteTextFile(Full(this->directory.GetPath(), FONT_T), "font 1");
                WriteMeta(this->directory.GetPath(), FONT_T, GUID_A);
            }
            this->registry.Scan(this->directory.GetPath());
            auto created = TextureReloader::Create(this->directory.GetPath(), this->registry);
            REQUIRE(created.has_value());
            this->reloader = std::move(*created);
        }

        SDEngine::Tests::TemporaryDirectory directory;
        AssetRegistry registry;
        std::unique_ptr<TextureReloader> reloader;
    };

    // 5 秒まで Update を繰り返し、変わったフォントがあれば、その一覧を返す。
    std::vector<AssetGuid> WaitForChangedFonts(TextureReloader& reloader)
    {
        const auto deadline = std::chrono::steady_clock::now() + std::chrono::seconds(5);
        while (std::chrono::steady_clock::now() < deadline)
        {
            (void)reloader.Update();
            const auto fonts = reloader.GetChangedFonts();
            if (!fonts.empty())
            {
                return {fonts.begin(), fonts.end()};
            }
            std::this_thread::sleep_for(std::chrono::milliseconds(5));
        }
        return {};
    }

    // 変更が届き終えるまで待ってから Update を 5 回呼び、変わったフォントを数える。
    size_t CountChangedFontsAfterQuiet(TextureReloader& reloader)
    {
        std::this_thread::sleep_for(std::chrono::milliseconds(400));
        size_t count = 0;
        for (int32_t attempt = 0; attempt < 5; ++attempt)
        {
            (void)reloader.Update();
            count += reloader.GetChangedFonts().size();
        }
        return count;
    }
}

TEST_CASE("a changed font is reported by its guid")
{
    FontProject project(true);

    SDEngine::Tests::WriteTextFile(Full(project.directory.GetPath(), FONT_T), "font 2");

    const auto fonts = WaitForChangedFonts(*project.reloader);
    REQUIRE(fonts.size() == 1);
    CHECK(fonts[0] == *AssetGuid::Parse(GUID_A));

    // 同じ書き込みの知らせが遅れて届くことがあるので、届き終えてから、変更の無い Update を確かめる。
    std::this_thread::sleep_for(std::chrono::milliseconds(400));
    (void)project.reloader->Update();
    (void)project.reloader->Update();
    CHECK(project.reloader->GetChangedFonts().empty());
}

TEST_CASE("a font is reported when its meta arrives later")
{
    FontProject project(false);
    constexpr std::string_view FONT_LATE = "Assets/Fonts/Late.ttf";
    SDEngine::Tests::WriteTextFile(Full(project.directory.GetPath(), FONT_LATE), "font");

    CHECK(CountChangedFontsAfterQuiet(*project.reloader) == 0);

    WriteMeta(project.directory.GetPath(), FONT_LATE, GUID_B);

    const auto fonts = WaitForChangedFonts(*project.reloader);
    REQUIRE(fonts.size() == 1);
    CHECK(fonts[0] == *AssetGuid::Parse(GUID_B));
}

TEST_CASE("a removed font is not reported")
{
    FontProject project(true);

    REQUIRE(std::filesystem::remove(Full(project.directory.GetPath(), FONT_T)));

    CHECK(CountChangedFontsAfterQuiet(*project.reloader) == 0);
}

TEST_CASE("texture reloader: reports changed animator controllers")
{
    constexpr std::string_view CONTROLLER = "Assets/Fonts/C.controller";
    SDEngine::Tests::TemporaryDirectory directory;
    std::filesystem::create_directories(Full(directory.GetPath(), "Assets/Fonts"));
    SDEngine::Tests::WriteTextFile(Full(directory.GetPath(), CONTROLLER), "controller 1");
    WriteMeta(directory.GetPath(), CONTROLLER, GUID_A);
    AssetRegistry registry;
    registry.Scan(directory.GetPath());
    const auto created = TextureReloader::Create(directory.GetPath(), registry);
    REQUIRE(created.has_value());
    TextureReloader& reloader = **created;

    SDEngine::Tests::WriteTextFile(Full(directory.GetPath(), CONTROLLER), "controller 2");

    std::vector<AssetGuid> changed;
    const auto deadline = std::chrono::steady_clock::now() + std::chrono::seconds(5);
    while (changed.empty() && std::chrono::steady_clock::now() < deadline)
    {
        CHECK(reloader.Update().empty());
        CHECK(reloader.GetChangedFonts().empty());
        const auto controllers = reloader.GetChangedAnimatorControllers();
        changed.assign(controllers.begin(), controllers.end());
        std::this_thread::sleep_for(std::chrono::milliseconds(5));
    }
    REQUIRE(changed.size() == 1);
    CHECK(changed[0] == *AssetGuid::Parse(GUID_A));

    // 同じ書き込みの知らせが遅れて届くことがあるので、届き終えてから、変更の無い Update を確かめる。
    std::this_thread::sleep_for(std::chrono::milliseconds(400));
    (void)reloader.Update();
    (void)reloader.Update();
    CHECK(reloader.GetChangedAnimatorControllers().empty());
}

TEST_CASE("texture reloader: reports changed avatar masks")
{
    constexpr std::string_view MASK = "Assets/Fonts/M.mask";
    SDEngine::Tests::TemporaryDirectory directory;
    std::filesystem::create_directories(Full(directory.GetPath(), "Assets/Fonts"));
    SDEngine::Tests::WriteTextFile(Full(directory.GetPath(), MASK), "mask 1");
    WriteMeta(directory.GetPath(), MASK, GUID_A);
    AssetRegistry registry;
    registry.Scan(directory.GetPath());
    const auto created = TextureReloader::Create(directory.GetPath(), registry);
    REQUIRE(created.has_value());
    TextureReloader& reloader = **created;

    SDEngine::Tests::WriteTextFile(Full(directory.GetPath(), MASK), "mask 2");

    std::vector<AssetGuid> changed;
    const auto deadline = std::chrono::steady_clock::now() + std::chrono::seconds(5);
    while (changed.empty() && std::chrono::steady_clock::now() < deadline)
    {
        CHECK(reloader.Update().empty());
        CHECK(reloader.GetChangedAnimatorControllers().empty());
        const auto masks = reloader.GetChangedAvatarMasks();
        changed.assign(masks.begin(), masks.end());
        std::this_thread::sleep_for(std::chrono::milliseconds(5));
    }
    REQUIRE(changed.size() == 1);
    CHECK(changed[0] == *AssetGuid::Parse(GUID_A));
}

TEST_CASE("a changed audio clip is reported by its guid")
{
    // TextureReloader は音を開かないので、中身は短い文字列でよい。
    for (const std::string_view path : {"Assets/Audio/A.wav", "Assets/Audio/A.ogg", "Assets/Audio/A.mp3",
                                        "Assets/Audio/A.flac", "Assets/Audio/A.WAV"})
    {
        CAPTURE(path);
        SDEngine::Tests::TemporaryDirectory directory;
        std::filesystem::create_directories(Full(directory.GetPath(), "Assets/Audio"));
        SDEngine::Tests::WriteTextFile(Full(directory.GetPath(), path), "audio 1");
        WriteMeta(directory.GetPath(), path, GUID_A);
        AssetRegistry registry;
        registry.Scan(directory.GetPath());
        auto reloader = TextureReloader::Create(directory.GetPath(), registry);
        REQUIRE(reloader.has_value());

        SDEngine::Tests::WriteTextFile(Full(directory.GetPath(), path), "audio 2");

        std::vector<AssetGuid> clips;
        bool has_changed_font = false;
        const auto deadline = std::chrono::steady_clock::now() + std::chrono::seconds(5);
        while (clips.empty() && std::chrono::steady_clock::now() < deadline)
        {
            (void)(*reloader)->Update();
            const auto changed = (*reloader)->GetChangedAudioClips();
            clips.assign(changed.begin(), changed.end());
            has_changed_font = has_changed_font || !(*reloader)->GetChangedFonts().empty();
            if (clips.empty())
            {
                std::this_thread::sleep_for(std::chrono::milliseconds(5));
            }
        }
        REQUIRE(clips.size() == 1);
        CHECK(clips[0] == *AssetGuid::Parse(GUID_A));
        CHECK_FALSE(has_changed_font);

        // 同じ書き込みの知らせが遅れて届くことがあるので、届き終えてから、変更の無い Update を確かめる。
        std::this_thread::sleep_for(std::chrono::milliseconds(400));
        (void)(*reloader)->Update();
        (void)(*reloader)->Update();
        CHECK((*reloader)->GetChangedAudioClips().empty());
    }
}

TEST_CASE("texture reloader: reports changed mixers")
{
    constexpr std::string_view MIXER = "Assets/Audio/M.mixer";
    SDEngine::Tests::TemporaryDirectory directory;
    std::filesystem::create_directories(Full(directory.GetPath(), "Assets/Audio"));
    SDEngine::Tests::WriteTextFile(Full(directory.GetPath(), MIXER), "mixer 1");
    WriteMeta(directory.GetPath(), MIXER, GUID_A);
    AssetRegistry registry;
    registry.Scan(directory.GetPath());
    const auto created = TextureReloader::Create(directory.GetPath(), registry);
    REQUIRE(created.has_value());
    TextureReloader& reloader = **created;

    SDEngine::Tests::WriteTextFile(Full(directory.GetPath(), MIXER), "mixer 2");

    std::vector<AssetGuid> changed;
    const auto deadline = std::chrono::steady_clock::now() + std::chrono::seconds(5);
    while (changed.empty() && std::chrono::steady_clock::now() < deadline)
    {
        CHECK(reloader.Update().empty());
        CHECK(reloader.GetChangedAnimatorControllers().empty());
        const auto mixers = reloader.GetChangedAudioMixers();
        changed.assign(mixers.begin(), mixers.end());
        std::this_thread::sleep_for(std::chrono::milliseconds(5));
    }
    REQUIRE(changed.size() == 1);
    CHECK(changed[0] == *AssetGuid::Parse(GUID_A));
}

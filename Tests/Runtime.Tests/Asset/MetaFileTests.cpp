#include <array>
#include <string>

#include <doctest/doctest.h>

#include "Asset/AssetGuid.h"
#include "Asset/MetaFile.h"
#include "Common/TestData.h"
#include "Common/TestFiles.h"

using SDEngine::Asset::AssetGuid;
using SDEngine::Asset::HasMeta;
using SDEngine::Asset::ReadMetaFile;

namespace
{
    std::string ReadSample(std::string_view name)
    {
        return SDEngine::Tests::ReadAllBytes(SDEngine::Tests::TestDataPath(std::string("Meta/") + std::string(name)));
    }
}

TEST_CASE("AssetGuid accepts only 32 lowercase hex digits without hyphens")
{
    const auto guid = AssetGuid::Parse("0123456789abcdef0123456789abcdef");
    REQUIRE(guid.has_value());
    CHECK(guid->ToString() == "0123456789abcdef0123456789abcdef");

    CHECK_FALSE(AssetGuid::Parse("0123456789ABCDEF0123456789ABCDEF").has_value());
    CHECK_FALSE(AssetGuid::Parse("01234567-89ab-cdef-0123-456789abcdef").has_value());
    CHECK_FALSE(AssetGuid::Parse("0123456789abcdef").has_value());
    CHECK_FALSE(AssetGuid::Parse("").has_value());
}

TEST_CASE("ReadMetaFile reads a texture meta written by the editor")
{
    const auto meta = ReadMetaFile(ReadSample("Brick.png.meta"));

    INFO((meta.has_value() ? std::string() : meta.error().message));
    REQUIRE(meta.has_value());
    CHECK(meta->file_format_version == 2);
    CHECK(meta->guid.ToString() == "0123456789abcdef0123456789abcdef");
    CHECK(meta->importer == "TextureImporter");
    CHECK_FALSE(meta->main_object_file_id.has_value());
    CHECK(meta->sub_assets.empty());
}

TEST_CASE("ReadMetaFile reads the sub-asset table of a model")
{
    const auto meta = ReadMetaFile(ReadSample("Sponza.gltf.meta"));

    REQUIRE(meta.has_value());
    CHECK(meta->importer == "ModelImporter");
    CHECK(meta->guid.ToString() == "11111111222222223333333344444444");
    REQUIRE(meta->sub_assets.size() == 2);
    CHECK(meta->sub_assets[0].type == "Mesh");
    CHECK(meta->sub_assets[0].name == "Floor");
    CHECK(meta->sub_assets[0].file_id == 4300000);
    CHECK(meta->sub_assets[1].type == "Material");
    CHECK(meta->sub_assets[1].file_id == -7);
}

TEST_CASE("ReadMetaFile reads mainObjectFileID of a native format asset and the default importer of a scene")
{
    const auto profile = ReadMetaFile(ReadSample("Sky.volumeprofile.meta"));
    REQUIRE(profile.has_value());
    CHECK(profile->importer == "NativeFormatImporter");
    CHECK(profile->main_object_file_id == 11400000);

    const auto scene = ReadMetaFile(ReadSample("Level.scene.meta"));
    REQUIRE(scene.has_value());
    CHECK(scene->importer == "DefaultImporter");
}

TEST_CASE("ReadMetaFile skips importer settings it does not know")
{
    const auto meta = ReadMetaFile("fileFormatVersion: 2\nguid: 0123456789abcdef0123456789abcdef\nTextureImporter:\n  "
                                   "sRGBTexture: 0\n  maxTextureSize: 512\n");

    REQUIRE(meta.has_value());
    CHECK(meta->importer == "TextureImporter");
}

TEST_CASE("ReadMetaFile returns an error instead of throwing for a broken file")
{
    const std::array<std::string_view, 7> broken = {
        "",
        "- a\n- b\n",
        "fileFormatVersion: 2\n",
        "fileFormatVersion: 2\nguid: not-a-guid\n",
        "fileFormatVersion: 2\nguid: 0123456789ABCDEF0123456789ABCDEF\n",
        "guid: 0123456789abcdef0123456789abcdef\n",
        "fileFormatVersion: 2\nguid: [unclosed\n",
    };
    for (const std::string_view text : broken)
    {
        INFO(text);
        const auto meta = ReadMetaFile(text);
        CHECK_FALSE(meta.has_value());
    }
}

TEST_CASE("HasMeta uses the same table of extensions as the editor")
{
    for (const std::string_view path :
         {"Assets/A.scene", "Assets/A.volumeprofile", "Assets/A.mat", "Assets/A.renderpipeline", "Assets/A.png",
          "Assets/A.DDS", "Assets/A.gltf", "Assets/A.glb", "Assets/A.fbx", "Assets/A.vrm", "Assets/A.vrma",
          "Assets/A.ttf", "Assets/A.otf", "Assets/A.TTF", "Assets/A.controller", "Assets/A.CONTROLLER",
          "Assets/A.mixer", "Assets/A.MIXER"})
    {
        INFO(path);
        CHECK(HasMeta(path));
    }
    for (const std::string_view path : {"Assets/A.wav", "Assets/A.ogg", "Assets/A.mp3", "Assets/A.flac", "Assets/A.WAV",
                                        "Assets/A.OGG", "Assets/A.MP3", "Assets/A.FLAC"})
    {
        INFO(path);
        CHECK(HasMeta(path));
    }
    for (const std::string_view path : {"Assets/Shaders/Common.hlsl", "Assets/LICENSE.md", "Assets/base.bin",
                                        "Assets/noextension", "Assets/dir.png/noextension", "Assets/A.ttc"})
    {
        INFO(path);
        CHECK_FALSE(HasMeta(path));
    }
}

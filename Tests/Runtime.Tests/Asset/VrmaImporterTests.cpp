#include <algorithm>
#include <array>
#include <cstddef>
#include <cstdint>
#include <cstring>
#include <filesystem>
#include <fstream>
#include <map>
#include <set>
#include <string>
#include <vector>

#include <doctest/doctest.h>
#include <nlohmann/json.hpp>

#include "Asset/Vrm/VrmaImporter.h"
#include "Common/TestData.h"
#include "Core/Math.h"

namespace
{
    using SDEngine::Float3;
    using SDEngine::Float4;
    using SDEngine::Asset::AnimationClip;
    using SDEngine::Asset::BoneTrack;
    using SDEngine::Tests::AssetsPath;

    constexpr const char* WALK_VRMA = "Motions/Walk/walk_normal_002.vrma";

    constexpr uint32_t GLB_MAGIC = 0x46546C67;
    constexpr uint32_t GLB_JSON_CHUNK = 0x4E4F534A;
    constexpr uint32_t GLB_BIN_CHUNK = 0x004E4942;

    // 右手系から左手系へ（D-CNV-01）。回転は X と Y の成分を反転する。
    Float4 FlipZ(const Float4& rotation)
    {
        return {-rotation.x, -rotation.y, rotation.z, rotation.w};
    }

    Float3 FlipZ(const Float3& translation)
    {
        return {translation.x, translation.y, -translation.z};
    }

    // ファイルから直接読んだ 1 つのチャンネル（cgltf を使わない）。
    struct Channel
    {
        std::string bone;
        std::string path;
        std::string interpolation;
        std::vector<float> times;
        std::vector<float> values;
    };

    struct GlbContents
    {
        std::vector<Channel> channels;

        [[nodiscard]] const Channel& Find(const std::string& bone, const std::string& path) const
        {
            for (const Channel& channel : this->channels)
            {
                if (channel.bone == bone && channel.path == path)
                {
                    return channel;
                }
            }
            FAIL("channel not found: " << bone << " " << path);
            return this->channels.front();
        }
    };

    uint32_t ReadUint32(const std::vector<char>& bytes, size_t offset)
    {
        uint32_t value = 0;
        REQUIRE(offset + 4 <= bytes.size());
        std::memcpy(&value, bytes.data() + offset, 4);
        return value;
    }

    // JSON とバイナリのチャンクを直接読み、humanBones に当たるチャンネルのキーを取り出す。
    GlbContents ReadGlbDirectly(const std::string& path)
    {
        std::ifstream stream(std::filesystem::path(std::u8string(path.begin(), path.end())), std::ios::binary);
        REQUIRE(stream.good());
        const std::vector<char> bytes((std::istreambuf_iterator<char>(stream)), std::istreambuf_iterator<char>());
        REQUIRE(ReadUint32(bytes, 0) == GLB_MAGIC);
        const uint32_t json_length = ReadUint32(bytes, 12);
        REQUIRE(ReadUint32(bytes, 16) == GLB_JSON_CHUNK);
        const nlohmann::json root = nlohmann::json::parse(std::string(bytes.data() + 20, json_length));
        const size_t bin_header = 20 + json_length;
        REQUIRE(ReadUint32(bytes, bin_header + 4) == GLB_BIN_CHUNK);
        const size_t bin_start = bin_header + 8;

        std::map<int, std::string> bone_of_node;
        for (const auto& [name, bone] : root["extensions"]["VRMC_vrm_animation"]["humanoid"]["humanBones"].items())
        {
            bone_of_node[bone["node"].get<int>()] = name;
        }

        const auto read_accessor = [&](int index, size_t components) {
            const nlohmann::json& accessor = root["accessors"][static_cast<size_t>(index)];
            const nlohmann::json& view = root["bufferViews"][accessor["bufferView"].get<size_t>()];
            REQUIRE(accessor["componentType"].get<int>() == 5126);
            REQUIRE(!view.contains("byteStride"));
            const size_t offset = bin_start + view.value("byteOffset", 0u) + accessor.value("byteOffset", 0u);
            const size_t count = accessor["count"].get<size_t>();
            std::vector<float> values(count * components);
            REQUIRE(offset + values.size() * 4 <= bytes.size());
            std::memcpy(values.data(), bytes.data() + offset, values.size() * 4);
            return values;
        };

        GlbContents contents;
        const nlohmann::json& animation = root["animations"][0];
        for (const nlohmann::json& channel : animation["channels"])
        {
            const auto bone = bone_of_node.find(channel["target"]["node"].get<int>());
            if (bone == bone_of_node.end())
            {
                continue;
            }
            const std::string target_path = channel["target"]["path"].get<std::string>();
            const nlohmann::json& sampler = animation["samplers"][channel["sampler"].get<size_t>()];
            Channel result;
            result.bone = bone->second;
            result.path = target_path;
            result.interpolation = sampler.value("interpolation", "LINEAR");
            result.times = read_accessor(sampler["input"].get<int>(), 1);
            result.values = read_accessor(sampler["output"].get<int>(), target_path == "rotation" ? 4 : 3);
            contents.channels.push_back(std::move(result));
        }
        return contents;
    }

    const BoneTrack& FindTrack(const AnimationClip& clip, const std::string& bone)
    {
        const auto found = std::ranges::find(clip.tracks, bone, &BoneTrack::bone);
        REQUIRE(found != clip.tracks.end());
        return *found;
    }

    // JSON とバイナリのチャンクを持つ GLB を組み立てる。
    std::vector<std::byte> BuildGlbWithBinary(std::string json, const std::vector<float>& binary)
    {
        while (json.size() % 4 != 0)
        {
            json.push_back(' ');
        }
        std::vector<std::byte> bytes;
        const auto append = [&bytes](uint32_t value) {
            for (uint32_t shift = 0; shift < 32; shift += 8)
            {
                bytes.push_back(static_cast<std::byte>((value >> shift) & 0xFF));
            }
        };
        const auto binary_size = static_cast<uint32_t>(binary.size() * 4);
        append(GLB_MAGIC);
        append(2);
        append(static_cast<uint32_t>(12 + 8 + json.size() + 8 + binary_size));
        append(static_cast<uint32_t>(json.size()));
        append(GLB_JSON_CHUNK);
        for (const char character : json)
        {
            bytes.push_back(static_cast<std::byte>(character));
        }
        append(binary_size);
        append(GLB_BIN_CHUNK);
        for (const float value : binary)
        {
            uint32_t bits = 0;
            std::memcpy(&bits, &value, 4);
            append(bits);
        }
        return bytes;
    }

    // hips（node 0）の回転のチャンネル 1 本（キー 2 個）だけを持つ最小の .vrma。interpolation は JSON の文字列。
    std::vector<std::byte> BuildMinimalVrma(const std::string& interpolation, size_t output_count = 2)
    {
        // 時刻 2 個（8 バイト）の次に、出力の VEC4 を output_count 個。
        const std::string output_bytes = std::to_string(output_count * 16);
        const std::string json =
            R"({"asset":{"version":"2.0"},"scene":0,"scenes":[{"nodes":[0]}],"nodes":[{"name":"Hips"}],)"
            R"("extensionsUsed":["VRMC_vrm_animation"],)"
            R"("extensions":{"VRMC_vrm_animation":{"specVersion":"1.0","humanoid":{"humanBones":{"hips":{"node":0}}}}},)"
            R"("buffers":[{"byteLength":)" +
            std::to_string(8 + output_count * 16) +
            R"(}],)"
            R"("bufferViews":[{"buffer":0,"byteOffset":0,"byteLength":8},{"buffer":0,"byteOffset":8,"byteLength":)" +
            output_bytes +
            R"(}],)"
            R"("accessors":[{"bufferView":0,"componentType":5126,"count":2,"type":"SCALAR","min":[0],"max":[1]},)"
            R"({"bufferView":1,"componentType":5126,"count":)" +
            std::to_string(output_count) +
            R"(,"type":"VEC4"}],)"
            R"("animations":[{"samplers":[{"input":0,"output":1,"interpolation":")" +
            interpolation + R"("}],"channels":[{"sampler":0,"target":{"node":0,"path":"rotation"}}]}]})";
        std::vector<float> binary = {0.0f, 1.0f, 0, 0, 0, 1, 0.1f, 0.2f, 0.3f, 0.9f};
        binary.resize(2 + output_count * 4, 0.0f);
        return BuildGlbWithBinary(json, binary);
    }
}

TEST_CASE("per-bone keyframes of the bundled walk match the values read directly from the file")
{
    const std::string path = AssetsPath(WALK_VRMA);
    const auto clip = SDEngine::Asset::ImportVrma(path);
    REQUIRE(clip.has_value());
    const GlbContents expected = ReadGlbDirectly(path);

    // 腰は回転と移動の 2 つのチャンネルを持つので、トラックの数はボーンの数（チャンネルの数より 1 つ少ない）。
    std::set<std::string> bones;
    for (const Channel& channel : expected.channels)
    {
        bones.insert(channel.bone);
    }
    CHECK(clip->tracks.size() == bones.size());
    CHECK(clip->tracks.size() == 21);

    for (const BoneTrack& track : clip->tracks)
    {
        INFO(track.bone);
        const Channel& channel = expected.Find(track.bone, "rotation");
        CHECK(channel.interpolation == "LINEAR");
        // 43_資材 §3: キー 31 個、0〜1.0 秒。チャンネルごとの数もファイルから数えた値と比べる。
        CHECK(track.rotation_keys.size() == 31);
        REQUIRE(track.rotation_keys.size() == channel.times.size());
        CHECK(track.rotation_keys.front().time == 0.0f);
        CHECK(track.rotation_keys.back().time == doctest::Approx(1.0f));
        for (const size_t key : {size_t{0}, size_t{10}, size_t{17}, size_t{30}})
        {
            INFO(key);
            const float* v = &channel.values[key * 4];
            CHECK(track.rotation_keys[key].time == channel.times[key]);
            CHECK(track.rotation_keys[key].value == FlipZ(Float4{v[0], v[1], v[2], v[3]}));
        }
    }
    CHECK(clip->GetLength() == doctest::Approx(1.0f));
}

TEST_CASE("translation keys are read for the bones that have translation channels")
{
    const std::string path = AssetsPath(WALK_VRMA);
    const auto clip = SDEngine::Asset::ImportVrma(path);
    REQUIRE(clip.has_value());
    const GlbContents expected = ReadGlbDirectly(path);

    size_t translation_channels = 0;
    for (const Channel& channel : expected.channels)
    {
        if (channel.path != "translation")
        {
            continue;
        }
        ++translation_channels;
        const BoneTrack& track = FindTrack(*clip, channel.bone);
        REQUIRE(track.translation_keys.size() == channel.times.size());
        for (size_t key = 0; key < channel.times.size(); ++key)
        {
            const float* v = &channel.values[key * 3];
            CHECK(track.translation_keys[key].time == channel.times[key]);
            CHECK(track.translation_keys[key].value == FlipZ(Float3{v[0], v[1], v[2]}));
        }
    }
    CHECK(translation_channels >= 1);
    // 移動のチャンネルを持たないボーンは、移動のキーを持たない。
    size_t tracks_with_translation = 0;
    for (const BoneTrack& track : clip->tracks)
    {
        tracks_with_translation += track.translation_keys.empty() ? 0 : 1;
    }
    CHECK(tracks_with_translation == translation_channels);
    // レストの姿勢（腰の移動は左手系にして持つ）。
    const BoneTrack& hips = FindTrack(*clip, "hips");
    CHECK(hips.rest_translation == FlipZ(Float3{0.0004083f, 0.939915f, 0.0006395f}));
}

TEST_CASE("STEP and CUBICSPLINE channels are rejected with a reason")
{
    SUBCASE("LINEAR is read (the builder itself is valid)")
    {
        const auto bytes = BuildMinimalVrma("LINEAR");
        const auto clip = SDEngine::Asset::ImportVrmaFromMemory(bytes);
        REQUIRE(clip.has_value());
        REQUIRE(clip->tracks.size() == 1);
        CHECK(clip->tracks[0].bone == "hips");
        REQUIRE(clip->tracks[0].rotation_keys.size() == 2);
        CHECK(clip->tracks[0].rotation_keys[1].value == Float4{-0.1f, -0.2f, 0.3f, 0.9f});
        CHECK(clip->GetLength() == doctest::Approx(1.0f));
    }
    SUBCASE("STEP")
    {
        const auto bytes = BuildMinimalVrma("STEP");
        const auto clip = SDEngine::Asset::ImportVrmaFromMemory(bytes);
        REQUIRE(!clip.has_value());
        CHECK(clip.error().reason.find("STEP") != std::string::npos);
    }
    SUBCASE("CUBICSPLINE")
    {
        const auto bytes = BuildMinimalVrma("CUBICSPLINE", 6);
        const auto clip = SDEngine::Asset::ImportVrmaFromMemory(bytes);
        REQUIRE(!clip.has_value());
        CHECK(clip.error().reason.find("CUBICSPLINE") != std::string::npos);
    }
}

TEST_CASE("a glTF without VRMC_vrm_animation is rejected with a reason")
{
    const std::string json = R"({"asset":{"version":"2.0"},"scene":0,"scenes":[{"nodes":[0]}],"nodes":[{"name":"A"}]})";
    const auto bytes = BuildGlbWithBinary(json, {});
    const auto clip = SDEngine::Asset::ImportVrmaFromMemory(bytes);
    REQUIRE(!clip.has_value());
    CHECK(clip.error().reason.find("VRMC_vrm_animation") != std::string::npos);
}

TEST_CASE("the idle clip is read when it has been placed")
{
    const std::filesystem::path idle_directory(AssetsPath("Motions/Idle"));
    if (!std::filesystem::exists(idle_directory))
    {
        MESSAGE("Assets/Motions/Idle is not placed yet (FR-AST-01)");
        return;
    }
    for (const auto& entry : std::filesystem::directory_iterator(idle_directory))
    {
        if (entry.path().extension() != ".vrma")
        {
            continue;
        }
        const std::u8string utf8 = entry.path().generic_u8string();
        const auto clip = SDEngine::Asset::ImportVrma(std::string(utf8.begin(), utf8.end()));
        CHECK(clip.has_value());
        if (clip.has_value())
        {
            CHECK(!clip->tracks.empty());
            CHECK(clip->GetLength() > 0.0f);
        }
    }
}

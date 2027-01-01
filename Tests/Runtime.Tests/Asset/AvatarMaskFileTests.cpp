#include <algorithm>
#include <array>
#include <cstddef>
#include <format>
#include <string>
#include <string_view>
#include <vector>

#include <doctest/doctest.h>

#include "Asset/AvatarMaskFile.h"
#include "Common/TestFiles.h"

namespace
{
    using namespace SDEngine::Asset;

    constexpr std::string_view ON = "01000000";
    constexpr std::string_view OFF = "00000000";

    std::string MakeMask(std::string_view body, std::string_view top_key = "AvatarMask")
    {
        return std::format("%YAML 1.1\n%TAG !u! tag:unity3d.com,2011:\n--- !u!319 &31900000\n{}:\n  m_Name: M\n{}",
                           top_key, body);
    }

    std::string Repeat(std::string_view text, size_t count)
    {
        std::string result;
        for (size_t i = 0; i < count; ++i)
        {
            result += text;
        }
        return result;
    }

    AvatarMaskData Load(const std::string& body)
    {
        const auto loaded = LoadAvatarMask(MakeMask(body));
        REQUIRE(loaded.has_value());
        return *loaded;
    }
}

TEST_CASE("avatar mask file: reads the file written by the editor")
{
    const auto loaded =
        LoadAvatarMaskFile(SDEngine::Tests::FindRepositoryRoot() / "Tests" / "Data" / "AvatarMask" / "upper_body.mask");
    REQUIRE(loaded.has_value());
    CHECK(loaded->parts == std::array<bool, AVATAR_MASK_PART_COUNT>{false, true, true, false, false, true, true, true,
                                                                    true, false, false, false, false});
}

TEST_CASE("avatar mask file: unusual values")
{
    const AvatarMaskData all;
    AvatarMaskData first_off;
    first_off.parts[0] = false;

    CHECK(Load("") == all);
    CHECK(Load("  m_Mask: \n") == all);
    CHECK(Load(std::format("  m_Mask: {}u\n", OFF)) == first_off);
    CHECK(Load(std::format("  m_Mask: {}\n", OFF)) == first_off);
    CHECK(Load(std::format("  m_Mask: {}02000000000000AA\n", OFF)) == first_off);
    CHECK(Load(std::format("  m_Mask: {}{}u\n  m_Elements:\n  - m_Path: Hips\n    m_Weight: 0\n", Repeat(ON, 13),
                           OFF)) == all);

    for (const std::string_view broken :
         {"  m_Mask: 0100\n", "  m_Mask: 0100000u0\n", "  m_Mask: 010000000g000000\n", "  m_Mask: {x: 1}\n"})
    {
        CAPTURE(broken);
        CHECK_FALSE(LoadAvatarMask(MakeMask(broken)).has_value());
    }
    CHECK_FALSE(LoadAvatarMask(MakeMask("  m_Mask: 01000000\n", "AnimatorController")).has_value());
}

TEST_CASE("avatar mask file: every humanoid bone has a part")
{
    struct Expected
    {
        AvatarMaskPart part;
        std::vector<std::string> bones;
    };
    const auto fingers = [](const std::string& side) {
        std::vector<std::string> bones = {side + "ThumbMetacarpal", side + "ThumbProximal", side + "ThumbDistal"};
        for (const std::string finger : {"Index", "Middle", "Ring", "Little"})
        {
            for (const std::string joint : {"Proximal", "Intermediate", "Distal"})
            {
                bones.push_back(side + finger + joint);
            }
        }
        return bones;
    };
    const std::array<Expected, 9> table = {{
        {AvatarMaskPart::Root, {"hips"}},
        {AvatarMaskPart::Body, {"spine", "chest", "upperChest"}},
        {AvatarMaskPart::Head, {"neck", "head", "leftEye", "rightEye", "jaw"}},
        {AvatarMaskPart::LeftLeg, {"leftUpperLeg", "leftLowerLeg", "leftFoot", "leftToes"}},
        {AvatarMaskPart::RightLeg, {"rightUpperLeg", "rightLowerLeg", "rightFoot", "rightToes"}},
        {AvatarMaskPart::LeftArm, {"leftShoulder", "leftUpperArm", "leftLowerArm", "leftHand"}},
        {AvatarMaskPart::RightArm, {"rightShoulder", "rightUpperArm", "rightLowerArm", "rightHand"}},
        {AvatarMaskPart::LeftFingers, fingers("left")},
        {AvatarMaskPart::RightFingers, fingers("right")},
    }};
    size_t count = 0;
    for (const Expected& expected : table)
    {
        for (const std::string& bone : expected.bones)
        {
            CAPTURE(bone);
            CHECK(FindAvatarMaskPart(bone) == expected.part);
            ++count;
        }
    }
    CHECK(count == 55);
    for (const std::string_view other : {"", "left", "tail", "leftTail", "Hips"})
    {
        CAPTURE(other);
        CHECK_FALSE(FindAvatarMaskPart(other).has_value());
    }
}

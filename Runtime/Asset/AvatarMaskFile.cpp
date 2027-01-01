#include "pch.h"
#include "Asset/AvatarMaskFile.h"

#include <algorithm>
#include <fstream>
#include <sstream>
#include <utility>

#include <ryml_std.hpp>

#include "Asset/SettingsYaml.h"

namespace SDEngine::Asset
{
    namespace
    {
        constexpr std::string_view TOP_KEY = "AvatarMask";
        constexpr std::string_view MASK_KEY = "m_Mask";
        constexpr std::string_view HEX_DIGITS = "0123456789abcdefABCDEF";
        // 部位 1 つの桁の数。32 ビットの数。
        constexpr size_t PART_DIGITS = 8;

        struct BonePart
        {
            std::string_view bone;
            AvatarMaskPart part;
        };

        // 左右の無い骨。
        constexpr std::array<BonePart, 9> CENTER_BONES = {{
            {"hips", AvatarMaskPart::Root},
            {"spine", AvatarMaskPart::Body},
            {"chest", AvatarMaskPart::Body},
            {"upperChest", AvatarMaskPart::Body},
            {"neck", AvatarMaskPart::Head},
            {"head", AvatarMaskPart::Head},
            {"leftEye", AvatarMaskPart::Head},
            {"rightEye", AvatarMaskPart::Head},
            {"jaw", AvatarMaskPart::Head},
        }};
        constexpr std::array<std::string_view, 4> LEG_BONES = {"UpperLeg", "LowerLeg", "Foot", "Toes"};
        constexpr std::array<std::string_view, 4> ARM_BONES = {"Shoulder", "UpperArm", "LowerArm", "Hand"};
        constexpr std::array<std::string_view, 5> FINGERS = {"Thumb", "Index", "Middle", "Ring", "Little"};

        std::unexpected<AvatarMaskError> Fail(std::string message)
        {
            return std::unexpected(AvatarMaskError{.message = std::move(message)});
        }

        Result<AvatarMaskData, AvatarMaskError> ReadData(c4::yml::ConstNodeRef object)
        {
            if (IsContainer(object, MASK_KEY))
            {
                return Fail("m_Mask が 1 つの値でない");
            }
            std::string_view digits = GetText(object, MASK_KEY);
            if (digits.ends_with('u'))
            {
                digits.remove_suffix(1);
            }
            if (digits.size() % PART_DIGITS != 0 || digits.find_first_not_of(HEX_DIGITS) != std::string_view::npos)
            {
                return Fail("m_Mask が 8 桁ごとの 16 進でない");
            }
            AvatarMaskData data;
            const size_t count = std::min(digits.size() / PART_DIGITS, data.parts.size());
            for (size_t i = 0; i < count; ++i)
            {
                // 0 かどうかだけを見るので、桁の並びの順は効かない。
                data.parts[i] =
                    digits.substr(i * PART_DIGITS, PART_DIGITS).find_first_not_of('0') != std::string_view::npos;
            }
            return data;
        }
    }

    Result<AvatarMaskData, AvatarMaskError> LoadAvatarMask(std::string_view yaml)
    {
        try
        {
            std::string body = ExtractBody(yaml);
            const c4::yml::Tree tree = c4::yml::parse_in_place(c4::substr(body.data(), body.size()));
            const c4::yml::ConstNodeRef root = tree.rootref();
            if (!root.is_map() || !root.has_child(ToSubstr(TOP_KEY)) || !root[ToSubstr(TOP_KEY)].is_map())
            {
                return Fail("最上位の鍵が AvatarMask でない");
            }
            return ReadData(root[ToSubstr(TOP_KEY)]);
        }
        catch (const c4::yml::ExceptionBasic&)
        {
            return Fail("Avatar Mask が YAML として読めない");
        }
    }

    Result<AvatarMaskData, AvatarMaskError> LoadAvatarMaskFile(const std::filesystem::path& path)
    {
        std::ifstream file(path, std::ios::binary);
        if (!file)
        {
            return Fail("ファイルを開けない");
        }
        std::ostringstream buffer;
        buffer << file.rdbuf();
        return LoadAvatarMask(buffer.str());
    }

    std::optional<AvatarMaskPart> FindAvatarMaskPart(std::string_view bone)
    {
        if (const auto found = std::ranges::find(CENTER_BONES, bone, &BonePart::bone); found != CENTER_BONES.end())
        {
            return found->part;
        }
        const bool is_left = bone.starts_with("left");
        if (!is_left && !bone.starts_with("right"))
        {
            return std::nullopt;
        }
        const std::string_view name = bone.substr(is_left ? 4 : 5);
        if (std::ranges::contains(LEG_BONES, name))
        {
            return is_left ? AvatarMaskPart::LeftLeg : AvatarMaskPart::RightLeg;
        }
        if (std::ranges::contains(ARM_BONES, name))
        {
            return is_left ? AvatarMaskPart::LeftArm : AvatarMaskPart::RightArm;
        }
        if (std::ranges::any_of(FINGERS, [name](std::string_view finger) { return name.starts_with(finger); }))
        {
            return is_left ? AvatarMaskPart::LeftFingers : AvatarMaskPart::RightFingers;
        }
        return std::nullopt;
    }
}

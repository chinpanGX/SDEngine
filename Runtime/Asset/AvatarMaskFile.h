#pragma once

#include <array>
#include <cstddef>
#include <cstdint>
#include <filesystem>
#include <optional>
#include <string>
#include <string_view>

#include "Core/Result.h"

namespace SDEngine::Asset
{
    // 番号は Unity の AvatarMaskBodyPart と同じ。エディタの AvatarMaskData も同じ。
    enum class AvatarMaskPart : uint8_t
    {
        Root = 0,
        Body = 1,
        Head = 2,
        LeftLeg = 3,
        RightLeg = 4,
        LeftArm = 5,
        RightArm = 6,
        LeftFingers = 7,
        RightFingers = 8,
        // IK の 4 つは、読んで残すだけ。動かす骨は無い。
        LeftFootIk = 9,
        RightFootIk = 10,
        LeftHandIk = 11,
        RightHandIk = 12,
    };

    inline constexpr size_t AVATAR_MASK_PART_COUNT = 13;

    // Avatar Mask（.mask）の値。
    struct AvatarMaskData
    {
        // 添字は AvatarMaskPart の番号。真なら動かす。
        std::array<bool, AVATAR_MASK_PART_COUNT> parts = {true, true, true, true, true, true, true,
                                                          true, true, true, true, true, true};

        bool operator==(const AvatarMaskData&) const = default;
    };

    struct AvatarMaskError
    {
        std::string message;
    };

    // Avatar Mask の YAML を読む。m_Mask に無い部位は動かす。余りの桁と、m_Elements（Generic の骨の一覧）は使わない。
    // 次のときは AvatarMaskError。最上位の鍵が AvatarMask でない、YAML として読めない、m_Mask が 8 桁ごとの 16
    // 進でない。 決まりは、エディタの AvatarMaskSerializer と同じにする（違うと、エディタの表示と動きが違うため）。
    [[nodiscard]] Result<AvatarMaskData, AvatarMaskError> LoadAvatarMask(std::string_view yaml);

    [[nodiscard]] Result<AvatarMaskData, AvatarMaskError> LoadAvatarMaskFile(const std::filesystem::path& path);

    // bone は VRM の骨の名前（HumanoidBoneName）。表に無い名前は空。空の骨は、Mask で外さない。
    [[nodiscard]] std::optional<AvatarMaskPart> FindAvatarMaskPart(std::string_view bone);
}

#include "pch.h"

#include "Asset/Vrm/AnimationClip.h"

namespace SDEngine::Asset
{
    float AnimationClip::GetLength() const
    {
        float length = 0;
        for (const BoneTrack& track : this->tracks)
        {
            for (const RotationKey& key : track.rotation_keys)
            {
                length = std::max(length, key.time);
            }
            for (const TranslationKey& key : track.translation_keys)
            {
                length = std::max(length, key.time);
            }
        }
        return length;
    }
}

#include "pch.h"

#include "Scene/Animation/ClipSampler.h"

#include <algorithm>
#include <cmath>

namespace SDEngine::Scene
{
    namespace
    {
        // time を含む区間 [i, i + 1] の i を返す（keys は 2 つ以上。前後の端は呼び出し側で処理済み）。
        template <typename Keys> size_t FindSegment(const Keys& keys, double time)
        {
            const auto it = std::upper_bound(keys.begin(), keys.end(), time, [](double t, const auto& key) {
                return t < static_cast<double>(key.time);
            });
            return static_cast<size_t>(it - keys.begin()) - 1;
        }

        Float4 SlerpShortest(const Float4& a, const Float4& b, double s)
        {
            const double ax = a.x, ay = a.y, az = a.z, aw = a.w;
            double bx = b.x, by = b.y, bz = b.z, bw = b.w;
            double dot = ax * bx + ay * by + az * bz + aw * bw;
            if (dot < 0)
            {
                bx = -bx;
                by = -by;
                bz = -bz;
                bw = -bw;
                dot = -dot;
            }
            double wa = 1.0 - s;
            double wb = s;
            if (dot < 0.9995)
            {
                const double theta = std::acos(dot);
                const double inverse_sin = 1.0 / std::sin(theta);
                wa = std::sin((1.0 - s) * theta) * inverse_sin;
                wb = std::sin(s * theta) * inverse_sin;
            }
            const double x = wa * ax + wb * bx;
            const double y = wa * ay + wb * by;
            const double z = wa * az + wb * bz;
            const double w = wa * aw + wb * bw;
            const double length = std::sqrt(x * x + y * y + z * z + w * w);
            return {static_cast<float>(x / length), static_cast<float>(y / length), static_cast<float>(z / length),
                    static_cast<float>(w / length)};
        }
    }

    double WrapClipTime(double time, float length, bool loop)
    {
        if (!(length > 0.0f))
            return 0.0;
        const double len = static_cast<double>(length);
        if (loop)
        {
            const double wrapped = std::fmod(time, len);
            return wrapped < 0 ? wrapped + len : wrapped;
        }
        return std::clamp(time, 0.0, len);
    }

    void SampleClip(const Asset::AnimationClip& clip, double time, std::span<SampledTrackPose> out)
    {
        for (size_t i = 0; i < clip.tracks.size() && i < out.size(); ++i)
        {
            const Asset::BoneTrack& track = clip.tracks[i];
            SampledTrackPose& pose = out[i];

            const auto& rotations = track.rotation_keys;
            pose.has_rotation = !rotations.empty();
            if (pose.has_rotation)
            {
                if (rotations.size() == 1 || time <= rotations.front().time)
                    pose.rotation = rotations.front().value;
                else if (time >= rotations.back().time)
                    pose.rotation = rotations.back().value;
                else
                {
                    const size_t k = FindSegment(rotations, time);
                    const double span = static_cast<double>(rotations[k + 1].time) - rotations[k].time;
                    const double s = (time - rotations[k].time) / span;
                    pose.rotation = SlerpShortest(rotations[k].value, rotations[k + 1].value, s);
                }
            }

            const auto& translations = track.translation_keys;
            pose.has_translation = !translations.empty();
            if (pose.has_translation)
            {
                if (translations.size() == 1 || time <= translations.front().time)
                    pose.translation = translations.front().value;
                else if (time >= translations.back().time)
                    pose.translation = translations.back().value;
                else
                {
                    const size_t k = FindSegment(translations, time);
                    const double span = static_cast<double>(translations[k + 1].time) - translations[k].time;
                    const double s = (time - translations[k].time) / span;
                    const Float3& a = translations[k].value;
                    const Float3& b = translations[k + 1].value;
                    pose.translation = {static_cast<float>(a.x + (b.x - a.x) * s),
                                        static_cast<float>(a.y + (b.y - a.y) * s),
                                        static_cast<float>(a.z + (b.z - a.z) * s)};
                }
            }
        }
    }
}

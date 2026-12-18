#include "Runtime/DemoRunStats.h"

#include <algorithm>
#include <cmath>
#include <format>
#include <fstream>

#include "Runtime/ScriptTimeOfDayFields.h"
#include "Scene/NamedFieldAccess.h"

namespace SDEngine
{
    float DemoRunFrameTime(float start, uint32_t frame, double fixed_delta, float day_length)
    {
        // 時刻を進めるシステムと同じ下限を使うために、型情報に書いた Day Length の下限を引く。
        const double length = std::max(
            day_length,
            Scene::FindFloatFieldMin(TimeOfDayFields::COMPONENT, TimeOfDayFields::DAY_LENGTH).value_or(day_length));
        const double time = static_cast<double>(start) + static_cast<double>(frame) * fixed_delta / length;
        // 1 日を回し切ったフレーム（double でも 1 をわずかに越えることがある）は、0 に戻さず 1 にする。
        constexpr double END_TOLERANCE = 1e-6;
        if (time <= 1.0 + END_TOLERANCE)
        {
            return static_cast<float>(std::min(time, 1.0));
        }
        return static_cast<float>(time - std::floor(time));
    }

    DemoRunVerdict JudgeDemoRun(const DemoRunStats& stats, float max_luminance_delta)
    {
        DemoRunVerdict verdict;
        if (stats.frames.empty())
        {
            verdict.reason = "フレームの記録が無い";
            return verdict;
        }

        bool bones_moved = false;
        std::string first_failure;
        const DemoFrameRecord* previous = nullptr;
        for (const auto& record : stats.frames)
        {
            if (first_failure.empty() && (record.nan_count != 0 || record.inf_count != 0))
            {
                first_failure = std::format("フレーム {} に NaN が {} 個、Inf が {} 個ある", record.frame,
                                            record.nan_count, record.inf_count);
            }
            // NaN の平均輝度も範囲外として落とす。
            if (first_failure.empty() && !(record.mean_luminance > 0.0f && record.mean_luminance < 1.0f))
            {
                first_failure = std::format("フレーム {} の平均輝度 {} が 0 より大きく 1 より小さい範囲の外",
                                            record.frame, record.mean_luminance);
            }
            if (previous != nullptr)
            {
                const float delta = std::abs(record.mean_luminance - previous->mean_luminance);
                verdict.max_luminance_delta = std::max(verdict.max_luminance_delta, delta);
                if (first_failure.empty() && delta > max_luminance_delta)
                {
                    first_failure = std::format("フレーム {} と {} の平均輝度の差 {} が {} を超える", previous->frame,
                                                record.frame, delta, max_luminance_delta);
                }
            }
            bones_moved = bones_moved || record.bone_change_degrees > DEMO_BONE_CHANGE_MIN_DEGREES;
            previous = &record;
        }
        if (first_failure.empty() && !bones_moved)
        {
            first_failure =
                std::format("ボーンの回転が {} 度を超えて変わるフレームが無い", DEMO_BONE_CHANGE_MIN_DEGREES);
        }
        verdict.passed = first_failure.empty();
        verdict.reason = std::move(first_failure);
        return verdict;
    }

    float RotationChangeDegrees(const Quaternion& a, const Quaternion& b)
    {
        // acos(dot) は 1 の近くで float の精度が足りないので、差と和の長さの atan2 で求める。
        const double dot = static_cast<double>(a.x) * b.x + static_cast<double>(a.y) * b.y +
                           static_cast<double>(a.z) * b.z + static_cast<double>(a.w) * b.w;
        const double sign = dot < 0.0 ? -1.0 : 1.0;
        const double dx = a.x - sign * b.x, dy = a.y - sign * b.y, dz = a.z - sign * b.z, dw = a.w - sign * b.w;
        const double sx = a.x + sign * b.x, sy = a.y + sign * b.y, sz = a.z + sign * b.z, sw = a.w + sign * b.w;
        const double difference = std::sqrt(dx * dx + dy * dy + dz * dz + dw * dw);
        const double sum = std::sqrt(sx * sx + sy * sy + sz * sz + sw * sw);
        constexpr double DEGREES_PER_RADIAN = 180.0 / 3.14159265358979323846;
        return static_cast<float>(4.0 * std::atan2(difference, sum) * DEGREES_PER_RADIAN);
    }

    Result<void, std::string> WriteDemoRunCsv(const DemoRunStats& stats, const std::filesystem::path& path)
    {
        if (path.has_parent_path())
        {
            std::error_code error;
            std::filesystem::create_directories(path.parent_path(), error);
        }
        std::ofstream file(path, std::ios::binary | std::ios::trunc);
        if (!file)
        {
            return std::unexpected(std::format("フレームの記録の CSV を開けない: {}", path.string()));
        }
        file << "frame,time,nan_count,inf_count,mean_luminance,bone_change_degrees\n";
        for (const auto& record : stats.frames)
        {
            file << std::format("{},{:.6f},{},{},{:.6f},{:.4f}\n", record.frame, record.time, record.nan_count,
                                record.inf_count, record.mean_luminance, record.bone_change_degrees);
        }
        if (!file)
        {
            return std::unexpected(std::format("フレームの記録の CSV を書けない: {}", path.string()));
        }
        return {};
    }
}

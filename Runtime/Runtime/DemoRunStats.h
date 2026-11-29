#pragma once

#include <cstdint>
#include <filesystem>
#include <string>
#include <vector>

#include "Core/Reflection/ValueTypes.h"
#include "Core/Result.h"

namespace SDEngine
{
    // 通し再生の 1 フレームの記録。
    struct DemoFrameRecord
    {
        uint32_t frame = 0;
        // そのフレームの時刻（TimeOfDay の time。0〜1。1 日を回し切ったフレームは 1）。
        float time = 0.0f;
        uint32_t nan_count = 0;
        uint32_t inf_count = 0;
        // Tonemap 後・出力エンコード前の線形の色の、Rec.709 輝度の画面平均（NaN と Inf の画素を除く）。
        float mean_luminance = 0.0f;
        // キャラクターのボーンの回転の、フレーム 0 からの変化の最大（度）。
        float bone_change_degrees = 0.0f;
    };

    // 通し再生の全フレームの記録。frames は始める前に 1 回だけ確保し、フレームの途中では確保しない。
    struct DemoRunStats
    {
        std::vector<DemoFrameRecord> frames;
    };

    struct DemoRunVerdict
    {
        bool passed = false;
        // 隣り合うフレームの平均輝度の差の最大。
        float max_luminance_delta = 0.0f;
        // 落ちたときの理由（日本語）。通ったときは空。
        std::string reason;
    };

    // ボーンが動いたとみなす、フレーム 0 からの回転の変化の下限（度）。
    constexpr float DEMO_BONE_CHANGE_MIN_DEGREES = 0.01f;

    // 全フレームを判定する。(a) NaN と Inf が無い、(b) 0 < 平均輝度 < 1、(c) 隣のフレームとの平均輝度の差が
    // max_luminance_delta 以下、(d) ボーンの回転の変化が下限を超えるフレームがある、のすべてで通る。
    [[nodiscard]] DemoRunVerdict JudgeDemoRun(const DemoRunStats& stats, float max_luminance_delta);

    // 通し再生の frame 番目の時刻（0〜1）。start から fixed_delta 秒ずつ進めた値を double で数え、float の足し算の
    // 誤差を溜めない。1 日をちょうど回し切った最後のフレームは、0 に戻さず 1 にする（太陽の向きは 0 と同じ）。
    [[nodiscard]] float DemoRunFrameTime(float start, uint32_t frame, double fixed_delta, float day_length);

    // 2 つの回転の間の角度（度。0〜180）。q と -q は同じ回転とみなす。0.01 度ほどの小さな差も測れる。
    [[nodiscard]] float RotationChangeDegrees(const Quaternion& a, const Quaternion& b);

    // 1 フレーム 1 行の CSV（frame,time,nan_count,inf_count,mean_luminance,bone_change_degrees）を書く。
    [[nodiscard]] Result<void, std::string> WriteDemoRunCsv(const DemoRunStats& stats,
                                                            const std::filesystem::path& path);
}

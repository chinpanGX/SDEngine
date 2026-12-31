// 自動露出の適応（FR-PP-03）。1 スレッド。ヒストグラムから目標の EV を求めて（Automatic）、EV を目標へ近づけ、
// 露出係数を書く。Fixed と Physical Camera は、ヒストグラムを見ずに EV を直に書く。ヒストグラムは最後に 0 に戻す。
// 式は CPU の RenderPipeline/Exposure.cpp（ComputeTargetEv、AdaptEv）と同じ順で計算する。
//
// ルート定数: 0 露出のバッファの UAV  1 モード（ExposureMode）  2 直に書く EV（Fixed の値か、カメラの EV100）
//   3 EV の下限（ヒストグラムの範囲）  4 EV の上限  5 百分率の下  6 百分率の上  7 Limit Min  8 Limit Max
//   9 Compensation  10 経過時間 [s]  11 暗所から明所の速さ  12 明所から暗所の速さ
//   13 適応のモード（ExposureAdaptationMode）  14 Post Exposure の倍率（2^EV）
//   15〜17 このフレームに塗った背景の色 RGB（塗らなければ負の値。Uber が読むので、そのまま書く）
#include "../Exposure.hlsli"

cbuffer AdaptConstants : register(b0)
{
    uint exposure_uav_index;
    int mode;
    float direct_ev;
    float ev_min;
    float ev_max;
    float low_percent;
    float high_percent;
    float limit_min;
    float limit_max;
    float compensation;
    float delta_seconds;
    float speed_dark_to_light;
    float speed_light_to_dark;
    int adaptation_mode;
    float post_exposure_scale;
    float background_color_r;
    float background_color_g;
    float background_color_b;
};

[numthreads(1, 1, 1)] void CSMain()
{
    RWByteAddressBuffer buffer = ResourceDescriptorHeap[exposure_uav_index];
    const float old_current = asfloat(buffer.Load(EXPOSURE_OFFSET_CURRENT));
    const float used = old_current > 0.0f ? old_current : 1.0f;
    const bool initialized = buffer.Load(EXPOSURE_OFFSET_INITIALIZED) != 0;
    const float previous_ev = asfloat(buffer.Load(EXPOSURE_OFFSET_EV));

    float ev = direct_ev - compensation;
    float display_target = ev;
    if (mode == 1)
    {
        const float fallback_ev = initialized ? previous_ev : direct_ev;
        float total = 0.0f;
        for (uint i = 0; i < EXPOSURE_HISTOGRAM_BIN_COUNT; ++i)
        {
            total += (float)buffer.Load(EXPOSURE_OFFSET_BINS + i * 4);
        }
        float target = fallback_ev;
        if (total > 0.0f)
        {
            const float low = total * low_percent * 0.01f;
            const float high = total * high_percent * 0.01f;
            const float bin_width = (ev_max - ev_min) / (float)EXPOSURE_HISTOGRAM_BIN_COUNT;
            float cumulative = 0.0f;
            float weighted_ev = 0.0f;
            float weight = 0.0f;
            for (uint j = 0; j < EXPOSURE_HISTOGRAM_BIN_COUNT; ++j)
            {
                const float count = (float)buffer.Load(EXPOSURE_OFFSET_BINS + j * 4);
                const float overlap = max(0.0f, min(cumulative + count, high) - max(cumulative, low));
                weighted_ev += overlap * (ev_min + ((float)j + 0.5f) * bin_width);
                weight += overlap;
                cumulative += count;
            }
            target = weight > 0.0f ? weighted_ev / weight : fallback_ev;
        }
        if (total <= 0.0f && initialized)
        {
            // 数える画素が無い（全部の画素が背景の色）。previous_ev は Compensation を引いたあとの値なので、
            // もう一度 Limit と Compensation を通すと、毎フレーム EV が動く。前の EV をそのまま保つ。
            ev = previous_ev;
            display_target = previous_ev;
        }
        else
        {
            target = clamp(target, limit_min, limit_max) - compensation;
            ev = target;
            display_target = target;
            if (initialized && adaptation_mode == 1)
            {
                const float speed = target > previous_ev ? speed_dark_to_light : speed_light_to_dark;
                ev = previous_ev + (target - previous_ev) * (1.0f - exp(-delta_seconds * speed));
            }
        }
        // 次のフレームのために、ヒストグラムを 0 に戻す。0 に戻す前に、表示用の領域へ写す（ヒストグラムの表示が読む）。
        for (uint k = 0; k < EXPOSURE_HISTOGRAM_BIN_COUNT; ++k)
        {
            buffer.Store(EXPOSURE_OFFSET_DISPLAY_BINS + k * 4, buffer.Load(EXPOSURE_OFFSET_BINS + k * 4));
            buffer.Store(EXPOSURE_OFFSET_BINS + k * 4, 0);
        }
    }
    buffer.Store(EXPOSURE_OFFSET_TARGET_EV, asuint(display_target));

    const float current = ComputeExposureFromEv100(ev);
    buffer.Store(EXPOSURE_OFFSET_CURRENT, asuint(current));
    buffer.Store(EXPOSURE_OFFSET_USED, asuint(used));
    buffer.Store(EXPOSURE_OFFSET_EV, asuint(ev));
    buffer.Store(EXPOSURE_OFFSET_INITIALIZED, 1);
    buffer.Store(EXPOSURE_OFFSET_UBER_SCALE, asuint(current / used * post_exposure_scale));
    buffer.Store3(EXPOSURE_OFFSET_BACKGROUND_COLOR,
                  asuint(float3(background_color_r, background_color_g, background_color_b)));
}

// 露出の式（FR-RND-02）。CPU の RenderPipeline/Exposure.cpp と同じ式、同じ順で計算する。
#ifndef SDENGINE_EXPOSURE_HLSLI
#define SDENGINE_EXPOSURE_HLSLI

// EV100 = log2(N^2 / t * 100 / S)。絞り N、シャッター速度 t、ISO S。EV の定義（log2(N^2 / t)）を ISO 100 に直した式。
// この式と、下の露出係数、輝度から EV への式（校正定数 K = 12.5）の出典: Lagarde と de Rousiers 2014
// "Moving Frostbite to Physically Based Rendering 3.0"（SIGGRAPH 2014 のコースノート）の 5.1 節。
float ComputeEv100(float aperture, float shutter_speed, float iso)
{
    return log2(aperture * aperture / shutter_speed * 100.0f / iso);
}

// 露出係数 = 1 / (1.2 * 2^EV100)。センサーが飽和する輝度（1.2 * 2^EV100）を 1 に写す。
float ComputeExposureFromEv100(float ev100)
{
    return 1.0f / (1.2f * exp2(ev100));
}

// ---- FR-PP-03 自動露出（CPU の RenderPipeline/Exposure.cpp と同じ式、同じ順） ----

static const uint EXPOSURE_HISTOGRAM_BIN_COUNT = 128;

// 露出のバッファ（バイトアドレス）の並び。ExposureState.h と合わせる。
static const uint EXPOSURE_OFFSET_CURRENT = 0;    // float 次のフレームのライティングが掛ける係数（このフレームの適応の結果）
static const uint EXPOSURE_OFFSET_USED = 4;       // float このフレームのライティングが掛けた係数
static const uint EXPOSURE_OFFSET_EV = 8;         // float 適応した EV
static const uint EXPOSURE_OFFSET_INITIALIZED = 12; // uint 初期化済みか
static const uint EXPOSURE_OFFSET_UBER_SCALE = 16;  // float Uber が掛ける倍率 = 現在 / 使った * Post Exposure
static const uint EXPOSURE_OFFSET_TARGET_EV = 20;   // float 適応の目標の EV（ヒストグラムの表示が読む）
static const uint EXPOSURE_OFFSET_BINS = 32;        // uint x 128
static const uint EXPOSURE_OFFSET_DISPLAY_BINS = 544; // uint x 128 0 に戻す前のビンの写し（ヒストグラムの表示が読む）
static const uint EXPOSURE_OFFSET_BACKGROUND_COLOR = 1056; // float x 3 このフレームに塗った背景の色（塗らなければ負の値）

// EV100 = log2(L * 100 / K)、K = 12.5 なので L * 8。
float ComputeEvFromLuminance(float luminance)
{
    return log2(luminance * 8.0f);
}

uint ComputeHistogramBin(float luminance, float ev_min, float ev_max)
{
    if (!(luminance > 0.0f))
    {
        return 0;
    }
    const float ev = ComputeEvFromLuminance(luminance);
    const float t = clamp((ev - ev_min) / (ev_max - ev_min), 0.0f, 1.0f);
    return min(EXPOSURE_HISTOGRAM_BIN_COUNT - 1, (uint)(t * (float)EXPOSURE_HISTOGRAM_BIN_COUNT));
}

uint ComputeMeteringWeight(int mode, float u, float v)
{
    const float dx = u - 0.5f;
    const float dy = v - 0.5f;
    const float distance_squared = dx * dx + dy * dy;
    if (mode == 1)
    {
        return distance_squared <= 0.05f * 0.05f ? 1u : 0u;
    }
    if (mode == 2)
    {
        return distance_squared <= 0.25f * 0.25f ? 4u : 1u;
    }
    return 1u;
}

// ライティングが Scene Color に掛ける露出係数（前のフレームの適応の結果）。バッファが無い（番号 0）か未初期化（値 0）なら 1。
float GetPreExposure(uint buffer_index)
{
    if (buffer_index == 0)
    {
        return 1.0f;
    }
    ByteAddressBuffer exposure_buffer = ResourceDescriptorHeap[buffer_index];
    const float value = asfloat(exposure_buffer.Load(EXPOSURE_OFFSET_CURRENT));
    return value > 0.0f ? value : 1.0f;
}

#endif

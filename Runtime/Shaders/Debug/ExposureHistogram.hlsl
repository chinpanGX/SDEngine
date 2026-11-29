// 露出のヒストグラムの重ね表示。出力の矩形の下 1/4 に半透明の帯を敷き、128 ビンの棒（Automatic のときだけ）、
// 百分率の範囲（範囲の棒を青くする）、現在の EV（黄）、目標の EV（緑）の線を描く。アルファで混ぜる。
// 並びと色は HDRP の Exposure のデバッグ表示に合わせたつもりだが、
// HDRP のソースで確かめていない（版と取得日の記録なし。確かめたらここに書く）。
//
// ルート定数: 0 露出のバッファ  1 百分率の下  2 百分率の上  3 Automatic か  4 sRGB に符号化するか
//   5 EV の下限（ヒストグラムの範囲）  6 EV の上限
#include "../Exposure.hlsli"

cbuffer HistogramConstants : register(b0)
{
    uint exposure_index;
    float low_percent;
    float high_percent;
    uint automatic;
    uint encode_srgb;
    float ev_min;
    float ev_max;
};

static const float BAND_TOP = 0.75f;

float4 VSMain(uint id : SV_VertexID, out float2 uv : TEXCOORD0) : SV_Position
{
    uv = float2((id << 1) & 2, id & 2);
    return float4(uv * float2(2, -2) + float2(-1, 1), 0, 1);
}

float3 LinearToSrgb(float3 c)
{
    return lerp(1.055f * pow(max(c, 0.0f), 1.0f / 2.4f) - 0.055f, c * 12.92f, step(c, 0.0031308f));
}

float EvToX(float ev)
{
    return (ev - ev_min) / (ev_max - ev_min);
}

float4 PSMain(float4 position : SV_Position, float2 uv : TEXCOORD0) : SV_Target
{
    if (uv.y < BAND_TOP)
    {
        discard;
    }
    ByteAddressBuffer exposure = ResourceDescriptorHeap[exposure_index];
    float height_in_band = 1.0f - (uv.y - BAND_TOP) / (1.0f - BAND_TOP); // 帯の下が 0、上が 1
    float4 color = float4(0.0f, 0.0f, 0.0f, 0.6f);

    if (automatic != 0)
    {
        float total = 0.0f;
        float peak = 0.0f;
        for (uint i = 0; i < EXPOSURE_HISTOGRAM_BIN_COUNT; ++i)
        {
            float count = (float)exposure.Load(EXPOSURE_OFFSET_DISPLAY_BINS + i * 4);
            total += count;
            peak = max(peak, count);
        }
        // 百分率の下と上が入るビン（Exposure Adapt の重み付けと同じ累積の数え方）。
        uint low_bin = 0;
        uint high_bin = EXPOSURE_HISTOGRAM_BIN_COUNT - 1;
        float cumulative = 0.0f;
        bool low_found = false;
        bool high_found = false;
        for (uint j = 0; j < EXPOSURE_HISTOGRAM_BIN_COUNT; ++j)
        {
            cumulative += (float)exposure.Load(EXPOSURE_OFFSET_DISPLAY_BINS + j * 4);
            if (!low_found && cumulative > total * low_percent * 0.01f)
            {
                low_bin = j;
                low_found = true;
            }
            if (!high_found && cumulative >= total * high_percent * 0.01f)
            {
                high_bin = j;
                high_found = true;
            }
        }
        uint bin = min(EXPOSURE_HISTOGRAM_BIN_COUNT - 1, (uint)(uv.x * (float)EXPOSURE_HISTOGRAM_BIN_COUNT));
        float count = (float)exposure.Load(EXPOSURE_OFFSET_DISPLAY_BINS + bin * 4);
        if (peak > 0.0f && height_in_band < count / peak)
        {
            bool in_range = bin >= low_bin && bin <= high_bin;
            color = in_range ? float4(0.35f, 0.6f, 1.0f, 0.9f) : float4(0.75f, 0.75f, 0.75f, 0.9f);
        }
    }

    float line_width = fwidth(uv.x) * 1.5f;
    float current_ev = asfloat(exposure.Load(EXPOSURE_OFFSET_EV));
    float target_ev = asfloat(exposure.Load(EXPOSURE_OFFSET_TARGET_EV));
    if (abs(uv.x - EvToX(target_ev)) < line_width)
    {
        color = float4(0.2f, 1.0f, 0.2f, 1.0f);
    }
    if (abs(uv.x - EvToX(current_ev)) < line_width)
    {
        color = float4(1.0f, 0.9f, 0.1f, 1.0f);
    }
    if (encode_srgb != 0)
    {
        color.rgb = LinearToSrgb(color.rgb);
    }
    return color;
}

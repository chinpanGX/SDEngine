// Uber のパス（FR-PP-01、FR-PP-02）。効果の順は D-PP-01: Lens Distortion、Chromatic Aberration、Bloom の合成（Dirt 込み）、
// Vignette、暫定の露出、LogC に変えて Color Grading の LUT（トーンマップ込み）。出力は Rgba16Float。
//
// ルート定数（UberConstants と同じ並び。float は float のビット。ベクトルは cbuffer の詰め方を避けて 1 つずつ）:
//   0 Scene Color の SRV  1 LUT の SRV  2 露出係数  3 flags  4 Bloom の SRV  5 Dirt の SRV  6 Dirt の強さ
//   7-9 Bloom の色（Tint x Intensity）  10 Lens の強さ  11-12 x、y の倍率  13-14 中心  15 拡大率
//   16 Chromatic Aberration の強さ  17-19 Vignette の色  20-21 中心  22 強さ  23 滑らかさ
#include "ColorSpace.hlsli"
#include "LensDistortion.hlsli"
#include "Sampling.hlsli"
#include "../Exposure.hlsli"

static const uint UBER_FLAG_LENS_DISTORTION = 1u << 0;
static const uint UBER_FLAG_CHROMATIC_ABERRATION = 1u << 1;
static const uint UBER_FLAG_BLOOM = 1u << 2;
static const uint UBER_FLAG_BLOOM_DIRT = 1u << 3;
static const uint UBER_FLAG_VIGNETTE = 1u << 4;
static const uint UBER_FLAG_VIGNETTE_ROUNDED = 1u << 5;

cbuffer UberConstants : register(b0)
{
    uint scene_color_index;
    uint lut_index;
    uint exposure_index;
    uint flags;
    uint bloom_index;
    uint dirt_index;
    float dirt_intensity;
    float bloom_tint_r;
    float bloom_tint_g;
    float bloom_tint_b;
    float lens_intensity;
    float lens_x_multiplier;
    float lens_y_multiplier;
    float lens_center_x;
    float lens_center_y;
    float lens_scale;
    float chromatic_aberration_intensity;
    float vignette_color_r;
    float vignette_color_g;
    float vignette_color_b;
    float vignette_center_x;
    float vignette_center_y;
    float vignette_intensity;
    float vignette_smoothness;
};

float4 VSMain(uint id : SV_VertexID) : SV_Position
{
    const float2 uv = float2((id << 1) & 2, id & 2);
    return float4(uv * float2(2, -2) + float2(-1, 1), 0, 1);
}

// 照明が掛けた露出と、今フレームの露出の差、Post Exposure を掛ける（FR-PP-03。Exposure.hlsli の EXPOSURE_OFFSET_UBER_SCALE）。
float3 ApplyExposure(float3 color)
{
    if (exposure_index == 0)
    {
        return color;
    }
    ByteAddressBuffer buffer = ResourceDescriptorHeap[exposure_index];
    return color * asfloat(buffer.Load(EXPOSURE_OFFSET_UBER_SCALE));
}

// 背景の色は、露出を掛けずに Scene Color へ書いてある。ApplyExposure の倍率のうち「今フレームの露出 / 照明が掛けた露出」
// は、照明が掛けた露出を直すための値なので、背景に掛けると、比が 1 でないフレーム（最初のフレームと、適応の途中）だけ
// 背景の明るさが変わる。背景の色のままの画素は、先にこの比で割って打ち消す。Post Exposure は、背景にも掛かる。
// 半透明の物が重なった画素は、色が変わっているので割らない（割ると、重なった物の明るさが変わる）。
float3 CancelExposureRatioOnBackground(float3 color)
{
    if (exposure_index == 0)
    {
        return color;
    }
    ByteAddressBuffer buffer = ResourceDescriptorHeap[exposure_index];
    const float3 background = asfloat(buffer.Load3(EXPOSURE_OFFSET_BACKGROUND_COLOR));
    const float current = asfloat(buffer.Load(EXPOSURE_OFFSET_CURRENT));
    const float used = asfloat(buffer.Load(EXPOSURE_OFFSET_USED));
    // 許す差は、半精度の丸め（Scene Color と TAA の出力の 2 回）より広く取る。塗らないフレームは background が負で、
    // 許す差も負になるので、どの画素も合わない。
    if (current > 0.0f && all(abs(color - background) <= background * 0.004f + 1.0e-6f))
    {
        return color * (used / current);
    }
    return color;
}

// 8 タップの手動の三線形。テクセルの中心は整数の位置（LogC の 0 と 1 が最初と最後のテクセル）。
float3 SampleLut(Texture3D<float4> lut, float3 log_color)
{
    // LUT の 1 辺は、テクスチャから取る（C++ の ColorGradingLut::SIZE と二重に持たない）。
    uint lut_width, lut_height, lut_depth;
    lut.GetDimensions(lut_width, lut_height, lut_depth);
    const int last = int(lut_width) - 1;
    const float3 position = saturate(log_color) * float(last);
    const int3 base = int3(floor(position));
    const float3 f = position - float3(base);
    const int3 next = min(base + 1, last);
    const float3 c000 = lut.Load(int4(base.x, base.y, base.z, 0)).rgb;
    const float3 c100 = lut.Load(int4(next.x, base.y, base.z, 0)).rgb;
    const float3 c010 = lut.Load(int4(base.x, next.y, base.z, 0)).rgb;
    const float3 c110 = lut.Load(int4(next.x, next.y, base.z, 0)).rgb;
    const float3 c001 = lut.Load(int4(base.x, base.y, next.z, 0)).rgb;
    const float3 c101 = lut.Load(int4(next.x, base.y, next.z, 0)).rgb;
    const float3 c011 = lut.Load(int4(base.x, next.y, next.z, 0)).rgb;
    const float3 c111 = lut.Load(int4(next.x, next.y, next.z, 0)).rgb;
    return lerp(lerp(lerp(c000, c100, f.x), lerp(c010, c110, f.x), f.y),
                lerp(lerp(c001, c101, f.x), lerp(c011, c111, f.x), f.y), f.z);
}

float4 PSMain(float4 position : SV_Position) : SV_Target
{
    Texture2D<float4> scene_color = ResourceDescriptorHeap[scene_color_index];
    Texture3D<float4> lut = ResourceDescriptorHeap[lut_index];
    uint width, height;
    scene_color.GetDimensions(width, height);
    const float2 original_uv = position.xy / float2(width, height);

    float2 uv = original_uv;
    if ((flags & UBER_FLAG_LENS_DISTORTION) != 0)
    {
        uv = DistortUv(uv, lens_intensity, float2(lens_x_multiplier, lens_y_multiplier),
                       float2(lens_center_x, lens_center_y), lens_scale);
    }

    float3 hdr;
    if ((flags & UBER_FLAG_CHROMATIC_ABERRATION) != 0)
    {
        // 中心から離れるほど大きく、色ごとに取る位置を中心の側へずらす。Unity の Post-processing Stack v1（933df23、MIT）の Uber の
        // 色収差を、3 タップに固定した形。スペクトルの表は持たず、3 つのタップを順に R、G、B に割り当てる。
        const float2 centered = 2.0 * uv - 1.0;
        // ずれの終わりまでを 3 つに分けた、1 タップ分の移動。
        const float2 tap_step = -centered * dot(centered, centered) * chromatic_aberration_intensity / 3.0;
        hdr = float3(SampleBilinear(scene_color, uv).r, SampleBilinear(scene_color, uv + tap_step).g,
                     SampleBilinear(scene_color, uv + 2.0 * tap_step).b);
    }
    else if ((flags & UBER_FLAG_LENS_DISTORTION) != 0)
    {
        hdr = SampleBilinear(scene_color, uv).rgb;
    }
    else
    {
        hdr = scene_color.Load(int3(int2(position.xy), 0)).rgb;
    }

    hdr = CancelExposureRatioOnBackground(hdr);

    if ((flags & UBER_FLAG_BLOOM) != 0)
    {
        Texture2D<float4> bloom = ResourceDescriptorHeap[bloom_index];
        float3 bloom_color = SampleBilinear(bloom, uv).rgb * float3(bloom_tint_r, bloom_tint_g, bloom_tint_b);
        if ((flags & UBER_FLAG_BLOOM_DIRT) != 0)
        {
            Texture2D<float4> dirt = ResourceDescriptorHeap[dirt_index];
            // Dirt は画面全体に引き伸ばす（アスペクト比は合わせない）。
            bloom_color *= SampleBilinear(dirt, original_uv).rgb * dirt_intensity;
        }
        hdr += bloom_color;
    }

    if ((flags & UBER_FLAG_VIGNETTE) != 0)
    {
        // 中心からの距離で縁を落とす。距離と落ち方は、Unity の Post-processing Stack v1（933df23、MIT）の Uber の
        // Vignette の式。v1 は Color を掛けるが、ここでは Color へ補間する（黒でない Color が、縁にそのまま出る）。
        // v1 の Roundness は持たない（Roundness が 1 のときと同じ形）。
        float2 distance = abs(original_uv - float2(vignette_center_x, vignette_center_y)) * vignette_intensity;
        if ((flags & UBER_FLAG_VIGNETTE_ROUNDED) != 0)
        {
            distance.x *= float(width) / float(height);
        }
        const float factor = pow(saturate(1.0 - dot(distance, distance)), vignette_smoothness * 5.0);
        hdr = lerp(float3(vignette_color_r, vignette_color_g, vignette_color_b), hdr, factor);
    }

    hdr = ApplyExposure(hdr);
    return float4(SampleLut(lut, LinearToLogC(max(hdr, 0.0f))), 1.0f);
}

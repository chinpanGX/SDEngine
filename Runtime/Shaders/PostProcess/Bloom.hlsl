// Bloom のパス。段の数と寸法は PostProcessEffects.cpp の MakeBloomPlan。
// 出典: Unity Post-processing Stack v1（v1 ブランチ 933df23、MIT License）の Bloom.cginc、Bloom.shader、
// BloomComponent.cs。Bloom.shader は Kino/Bloom v2（Copyright (C) 2015, 2016 Keijiro Takahashi、MIT License）。
// 取り入れたのは、4 点の箱の縮小、いちばん明るい成分で決めるしきい値、縮小の連鎖を下から上へ重ねていく組み方。
// 自前の設計（出典のコードは無い）: しきい値の前の上限、ひざの無いしきい値、上の段と Scatter で混ぜる重ね方、
// High Quality のときの双三次の引き伸ばし。
//   PSPrefilter: Scene Color を最初の縮小の大きさへ縮め、上限としきい値をかける
//   PSDownsample: 1 段下の大きさへ縮める
//   PSUpsample: 下の段を引き伸ばし、同じ大きさの上の段と Scatter で混ぜる
//
// ルート定数: 0 入力の SRV の番号  1 上の段の SRV の番号（Upsample だけ）  2 threshold  3 clamp  4 scatter
//            5 High Quality（0 か 1）
#include "Sampling.hlsli"

cbuffer BloomConstants : register(b0)
{
    uint input_index;
    uint high_index;
    float threshold;
    float clamp_value;
    float scatter;
    uint high_quality;
};

float4 VSMain(uint id : SV_VertexID, out float2 uv : TEXCOORD0) : SV_Position
{
    uv = float2((id << 1) & 2, id & 2);
    return float4(uv * float2(2, -2) + float2(-1, 1), 0, 1);
}

// 箱の縮小。入力の 1 テクセルだけ斜めに離れた 4 点を、双線形で読んで平均する。
// 半分に縮めるとき、出力の画素の中心は入力の 4 画素の角に来る。そこから 1 テクセル離すと、1 点が 2x2 画素の平均になり、
// 4 点で 4x4 画素を同じ重みで覆う。2x2 だけの平均より、細い明るい所のちらつきが減る。
float3 BoxDownsample(Texture2D<float4> input, float2 uv)
{
    uint width, height;
    input.GetDimensions(width, height);
    const float2 texel = 1.0 / float2(width, height);
    float3 sum = SampleBilinear(input, uv + texel * float2(-1, -1)).rgb;
    sum += SampleBilinear(input, uv + texel * float2(1, -1)).rgb;
    sum += SampleBilinear(input, uv + texel * float2(-1, 1)).rgb;
    sum += SampleBilinear(input, uv + texel * float2(1, 1)).rgb;
    return sum * 0.25;
}

float4 PSPrefilter(float4 position : SV_Position, float2 uv : TEXCOORD0) : SV_Target
{
    Texture2D<float4> input = ResourceDescriptorHeap[input_index];
    // 上限は、しきい値の前にかける。極端に明るい 1 画素が、すべての段へ広がって画面を白くするのを防ぐため。
    const float3 color = min(BoxDownsample(input, uv), clamp_value);
    // いちばん明るい成分がしきい値を超えた分だけを残す。3 成分に同じ倍率を掛けるので、色相は変わらない。
    // 分母の下限は、黒い画素で 0 で割らないため（このとき分子も 0 なので、結果は 0）。
    // 出典の下限（1e-5）とは違う値にしている。画像テストの基準がこの値で決まっている。
    // 変えると、しきい値が 1e-4 より小さいときに、暗い画素の出力が動く。
    const float brightness = max(color.r, max(color.g, color.b));
    const float kept = max(brightness - threshold, 0.0) / max(brightness, 1e-4);
    return float4(color * kept, 1.0);
}

float4 PSDownsample(float4 position : SV_Position, float2 uv : TEXCOORD0) : SV_Target
{
    Texture2D<float4> input = ResourceDescriptorHeap[input_index];
    return float4(BoxDownsample(input, uv), 1.0);
}

float4 PSUpsample(float4 position : SV_Position, float2 uv : TEXCOORD0) : SV_Target
{
    Texture2D<float4> low = ResourceDescriptorHeap[input_index];
    Texture2D<float4> high = ResourceDescriptorHeap[high_index];
    // 双線形の引き伸ばしは、小さい段の画素の格子が四角く見える。High Quality では、双三次でなめらかにする。
    float3 blurred;
    if (high_quality != 0)
    {
        blurred = SampleBicubic(low, uv).rgb;
    }
    else
    {
        blurred = SampleBilinear(low, uv).rgb;
    }
    // 足さずに混ぜる。段を重ねても明るさの合計が増えないので、Scatter は広がりだけを変える。
    // 0 なら上の段（狭いぼけ）だけ、1 なら下の段（広いぼけ）だけが残る。
    const float3 above = SampleBilinear(high, uv).rgb;
    return float4(lerp(above, blurred, scatter), 1.0);
}

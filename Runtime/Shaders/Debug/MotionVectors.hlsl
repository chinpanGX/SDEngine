// Motion Vectors の確認表示。向きを色相（+x が赤）、長さ（UV の単位）を明るさで出す。動かない画素は黒。
// ポストプロセスのあとに、出力の矩形（ビューポート）へ書く。
// 向きは 1 周で元に戻る量なので、同じく 1 周で元に戻る色相に写す。
// URP の Rendering Debugger の表示と同じかは、確かめていない。
//
// ルート定数: 0 Motion Vectors の SRV  1 幅  2 高さ  3 sRGB に符号化するか

cbuffer MotionVectorConstants : register(b0)
{
    uint motion_index;
    uint width;
    uint height;
    uint encode_srgb;
};

float4 VSMain(uint id : SV_VertexID, out float2 uv : TEXCOORD0) : SV_Position
{
    uv = float2((id << 1) & 2, id & 2);
    return float4(uv * float2(2, -2) + float2(-1, 1), 0, 1);
}

float3 LinearToSrgb(float3 c)
{
    return lerp(1.055f * pow(max(c, 0.0f), 1.0f / 2.4f) - 0.055f, c * 12.92f, step(c, 0.0031308f));
}

// 彩度 1 の HSV から RGB へ。色相を 6 倍すると、各チャンネルは、傾き 1 の台形（0 と 1 で切った |x - 3| - 1）を
// 1/3 周ずつずらした形になる。
float3 HueToRgb(float hue, float value)
{
    float3 k = frac(hue + float3(1.0f, 2.0f / 3.0f, 1.0f / 3.0f)) * 6.0f - 3.0f;
    return value * saturate(abs(k) - 1.0f);
}

float4 PSMain(float4 position : SV_Position, float2 uv : TEXCOORD0) : SV_Target
{
    Texture2D<float2> motion_texture = ResourceDescriptorHeap[motion_index];
    int2 size = int2(width, height);
    int2 pixel = clamp(int2(uv * float2(size)), int2(0, 0), size - 1);
    float2 motion = motion_texture.Load(int3(pixel, 0));
    float len = length(motion);
    float3 color = float3(0.0f, 0.0f, 0.0f);
    if (len > 0.0f)
    {
        float hue = atan2(motion.y, motion.x) / 6.28318530718f;
        color = HueToRgb(frac(hue + 1.0f), saturate(len));
    }
    if (encode_srgb != 0)
    {
        color = LinearToSrgb(color);
    }
    return float4(color, 1.0f);
}

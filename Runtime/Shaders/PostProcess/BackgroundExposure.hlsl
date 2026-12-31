// 背景の色から、Uber が掛ける露出の比を先に抜く。Exposure Adapt のあと、TAA、アップスケール、DoF、Bloom より前。
//
// Scene Color は「照明が掛けた露出」を掛けた値を持ち、Uber が「今フレームの露出 / 照明が掛けた露出」を掛けて直す。
// 背景の色は露出を掛けずに書いてあるので、比が 1 でないフレーム（最初のフレームと、適応の途中）は、この比の分だけ
// 明るさが変わる。背景の成分を、先に比で割っておく。
//
// Scene Color のアルファは、その画素に残っている背景の割合（Sky のパスが 1 を書き、半透明の物が 1 - アルファを掛ける）。
// 色は src * dst.a + dst で重ねる（PSO のブレンド）ので、出すのは「背景の色 * (1 / 比 - 1)」。比が 1 なら 0 で、
// Scene Color は変わらない。深度が 0 でない画素（物がある）は、アルファが背景の割合ではないので捨てる。
//
// ルート定数: 0 深度の SRV  1 露出のバッファの SRV  2〜4 背景の色 RGB（float のビット）
#include "../Exposure.hlsli"

cbuffer BackgroundExposureConstants : register(b0)
{
    uint depth_index;
    uint exposure_index;
    float background_color_r;
    float background_color_g;
    float background_color_b;
};

// Scene Color（半精度）に入る上限。比が大きいフレームで、無限大にしない。
static const float HALF_FLOAT_LIMIT = 60000.0f;

float4 VSMain(uint id : SV_VertexID) : SV_Position
{
    const float2 uv = float2((id << 1) & 2, id & 2);
    return float4(uv * float2(2, -2) + float2(-1, 1), 0, 1);
}

float4 PSMain(float4 position : SV_Position) : SV_Target
{
    Texture2D<float> depth_texture = ResourceDescriptorHeap[depth_index];
    if (depth_texture.Load(int3(int2(position.xy), 0)) > 0.0)
    {
        discard;
    }
    ByteAddressBuffer exposure = ResourceDescriptorHeap[exposure_index];
    const float current = asfloat(exposure.Load(EXPOSURE_OFFSET_CURRENT));
    const float used = asfloat(exposure.Load(EXPOSURE_OFFSET_USED));
    if (!(current > 0.0f))
    {
        discard;
    }
    const float3 background = float3(background_color_r, background_color_g, background_color_b);
    const float3 delta = background * (used / current - 1.0f);
    return float4(clamp(delta, -HALF_FLOAT_LIMIT, HALF_FLOAT_LIMIT), 0.0f);
}

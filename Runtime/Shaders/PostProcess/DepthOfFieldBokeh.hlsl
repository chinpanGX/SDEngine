// Bokeh の被写界深度。手前と奥の両方を、絞りの羽根の形のカーネルでぼかす。
// 手順は URP 17.7.0 の Shaders/PostProcessing/BokehDepthOfField.shader に合わせる: 半分の解像度で符号付きの
// CoC（UV の高さの単位、負が手前）を作り、中心と 3 つの輪（7、14、21 点）のカーネルで奥と手前を分けて集め、
// テントでならし、元の解像度で混ぜる。

#include "Sampling.hlsli"

cbuffer DepthOfFieldBokehConstants : register(b0)
{
    uint source_index;  // 読む色
    uint depth_index;   // Reverse-Z
    uint blur_index;    // Composite が読む、ぼかした色
    uint source_width;  // 読む色の大きさ
    uint source_height;
    float camera_near;
    float camera_far;
    float focus_distance;
    float max_coc;         // (A * F) / (P - F)
    float max_radius;      // CoC の上限（UV の高さの単位）
    float rcp_aspect;      // 高さ / 幅
    float blade_count;
    float blade_curvature; // 羽根の形の式の指数（1 - Blade Curvature）
    float blade_rotation;  // ラジアン
};

static const float DOF_PI = 3.14159265;
static const int KERNEL_RINGS = 4;
static const int KERNEL_POINTS_PER_RING = 7;
static const float KERNEL_SAMPLE_COUNT = 43.0;

float4 VSMain(uint id : SV_VertexID, out float2 uv : TEXCOORD0) : SV_Position
{
    uv = float2((id << 1) & 2, id & 2);
    return float4(uv * float2(2, -2) + float2(-1, 1), 0, 1);
}

float LinearEyeDepth(float depth)
{
    return camera_near * camera_far / (camera_near + depth * (camera_far - camera_near));
}

float Coc(float depth)
{
    float coc = (1.0 - focus_distance / LinearEyeDepth(depth)) * max_coc;
    return clamp(coc, -1.0, 1.0) * max_radius;
}

// 羽根の数で多角形にした、角度 phi の向きの半径の倍率。
float BladeShape(float phi)
{
    float nt = cos(DOF_PI / blade_count);
    float dt = cos(phi - (2.0 * DOF_PI / blade_count) * floor((blade_count * phi + DOF_PI) / (2.0 * DOF_PI)));
    return pow(nt / dt, blade_curvature);
}

float4 PrefilterPS(float4 position : SV_Position, float2 uv : TEXCOORD0) : SV_Target
{
    Texture2D<float4> source = ResourceDescriptorHeap[source_index];
    Texture2D<float> depth_texture = ResourceDescriptorHeap[depth_index];
    int2 base = int2(position.xy) * 2;
    int2 last = int2(source_width, source_height) - 1;
    float3 color = float3(0.0, 0.0, 0.0);
    float weight_sum = 0.0;
    float coc_min = 1e9;
    float coc_max = -1e9;
    [unroll] for (int i = 0; i < 4; ++i)
    {
        int2 p = min(base + int2(i & 1, i >> 1), last);
        float3 c = source.Load(int3(p, 0)).rgb;
        float sample_coc = Coc(depth_texture.Load(int3(p, 0)));
        float weight = 1.0 / (max(c.r, max(c.g, c.b)) + 1.0); // 明るい画素のちらつきを抑える
        color += c * weight;
        weight_sum += weight;
        coc_min = min(coc_min, sample_coc);
        coc_max = max(coc_max, sample_coc);
    }
    color /= weight_sum;
    float coc = (-coc_min > coc_max) ? coc_min : coc_max;
    // ピントの合った所（CoC が半分の解像度で 2 texel 未満）の色が、ぼけに混ざらないように弱める。
    float texel_y = 2.0 / source_height;
    color *= smoothstep(0.0, texel_y * 2.0, abs(coc));
    return float4(color, coc);
}

// 1 点を、奥（background）と手前（foreground）の重みで足す。
void Accumulate(float4 s, float dist, float center_coc, float margin, float texel_y, inout float4 background,
                inout float4 foreground)
{
    float background_coc = max(min(center_coc, s.a), 0.0);
    background += float4(s.rgb, 1.0) * saturate((background_coc - dist + margin) / margin);
    float foreground_weight = saturate((-s.a - dist + margin) / margin) * step(texel_y, -s.a);
    foreground += float4(s.rgb, 1.0) * foreground_weight;
}

float4 BlurPS(float4 position : SV_Position, float2 uv : TEXCOORD0) : SV_Target
{
    Texture2D<float4> source = ResourceDescriptorHeap[source_index];
    float texel_y = 1.0 / source_height;
    float margin = texel_y * 2.0;
    float4 center = source.Load(int3(int2(position.xy), 0));
    float4 background = float4(0.0, 0.0, 0.0, 0.0);
    float4 foreground = float4(0.0, 0.0, 0.0, 0.0);
    Accumulate(center, 0.0, center.a, margin, texel_y, background, foreground);
    for (int ring = 1; ring < KERNEL_RINGS; ++ring)
    {
        float bias = 1.0 / KERNEL_POINTS_PER_RING;
        float radius = (ring + bias) / (KERNEL_RINGS - 1.0 + bias);
        int points = ring * KERNEL_POINTS_PER_RING;
        for (int index = 0; index < points; ++index)
        {
            float phi = 2.0 * DOF_PI * index / points;
            float r = radius * BladeShape(phi);
            float angle = phi - blade_rotation;
            float2 displacement = float2(cos(angle), sin(angle)) * r * max_radius;
            float4 s = SampleBilinear(source, uv + float2(displacement.x * rcp_aspect, displacement.y));
            Accumulate(s, length(displacement), center.a, margin, texel_y, background, foreground);
        }
    }
    background.rgb /= background.a + (background.a == 0.0 ? 1.0 : 0.0);
    foreground.rgb /= foreground.a + (foreground.a == 0.0 ? 1.0 : 0.0);
    float alpha = saturate(foreground.a * DOF_PI / KERNEL_SAMPLE_COUNT);
    return float4(lerp(background.rgb, foreground.rgb, alpha), alpha);
}

float4 PostfilterPS(float4 position : SV_Position, float2 uv : TEXCOORD0) : SV_Target
{
    Texture2D<float4> source = ResourceDescriptorHeap[source_index];
    float2 texel = 1.0 / float2(source_width, source_height);
    float4 duv = texel.xyxy * float4(0.5, 0.5, -0.5, 0.0);
    float4 sum = SampleBilinear(source, uv - duv.xy) + SampleBilinear(source, uv - duv.zy) +
                 SampleBilinear(source, uv + duv.zy) + SampleBilinear(source, uv + duv.xy);
    return sum * 0.25;
}

float4 CompositePS(float4 position : SV_Position, float2 uv : TEXCOORD0) : SV_Target
{
    Texture2D<float4> source = ResourceDescriptorHeap[source_index];
    Texture2D<float> depth_texture = ResourceDescriptorHeap[depth_index];
    Texture2D<float4> blur = ResourceDescriptorHeap[blur_index];
    int2 pixel = int2(position.xy);
    float4 color = source.Load(int3(pixel, 0));
    float4 dof = SampleBilinear(blur, uv);
    float coc = Coc(depth_texture.Load(int3(pixel, 0)));
    float texel_y = 1.0 / source_height;
    float far_alpha = smoothstep(texel_y * 2.0, texel_y * 4.0, coc); // 奥のぼけの割合
    float alpha = far_alpha + dof.a - far_alpha * dof.a;
    return float4(lerp(color.rgb, dof.rgb, alpha), color.a);
}

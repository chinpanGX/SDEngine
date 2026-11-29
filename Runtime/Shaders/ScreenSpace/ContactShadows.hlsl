// Contact Shadows（FR-RND-09）。画素の世界座標から Directional ライトの向きへ length だけ、固定の 16 歩で深度バッファの
// 上を辿り、手前に物があれば影にする。出力は光の届く割合（1 が遮蔽なし、0 が接触影）。
// Deferred Lighting が min(影, 1 - opacity * (1 - マスク)) で Directional の影に掛ける。
//
// ルート定数: 0 リングの番号  1 フレームの定数のオフセット  2 深度の SRV  3 辿る長さ（m）  4-5 幅と高さ
cbuffer ContactShadowsConstants : register(b0)
{
    uint frame_ring_index;
    uint frame_ring_offset;
    uint depth_index;
    float trace_length;
    uint width;
    uint height;
};

static const uint FRAME_VIEW_PROJ = 0;
static const uint FRAME_INVERSE_VIEW_PROJ = 128;
static const uint FRAME_LIGHT_DIRECTION = 208;
static const uint FRAME_SCREEN = 240;
// 暫定の固定の歩数（決めたこと 4）。
static const uint STEP_COUNT = 16;

float4 VSMain(uint id : SV_VertexID) : SV_Position
{
    const float2 uv = float2((id << 1) & 2, id & 2);
    return float4(uv * float2(2, -2) + float2(-1, 1), 0, 1);
}

float4x4 LoadFrameMatrix(ByteAddressBuffer ring, uint offset)
{
    return float4x4(asfloat(ring.Load4(offset)), asfloat(ring.Load4(offset + 16)), asfloat(ring.Load4(offset + 32)),
                    asfloat(ring.Load4(offset + 48)));
}

// 画素の中心と深度から、世界座標を求める（Reverse-Z）。
float3 ReconstructWorld(float4x4 inverse_view_projection, float4 screen, float2 pixel, float depth)
{
    const float2 ndc = float2(pixel.x * screen.z * 2.0 - 1.0, 1.0 - pixel.y * screen.w * 2.0);
    const float4 world = mul(float4(ndc, depth, 1.0), inverse_view_projection);
    return world.xyz / world.w;
}

float InterleavedGradientNoise(float2 position)
{
    return frac(52.9829189 * frac(dot(position, float2(0.06711056, 0.00583715))));
}

float PSMain(float4 position : SV_Position) : SV_Target
{
    Texture2D<float> depth_texture = ResourceDescriptorHeap[depth_index];
    const float depth = depth_texture.Load(int3(int2(position.xy), 0));
    if (depth <= 0.0)
    {
        return 1.0;
    }
    ByteAddressBuffer ring = ResourceDescriptorHeap[frame_ring_index];
    const float4x4 view_projection = LoadFrameMatrix(ring, frame_ring_offset + FRAME_VIEW_PROJ);
    const float4x4 inverse_view_projection = LoadFrameMatrix(ring, frame_ring_offset + FRAME_INVERSE_VIEW_PROJ);
    const float3 to_light = asfloat(ring.Load3(frame_ring_offset + FRAME_LIGHT_DIRECTION));
    const float4 screen = asfloat(ring.Load4(frame_ring_offset + FRAME_SCREEN));

    const float3 origin = ReconstructWorld(inverse_view_projection, screen, position.xy, depth);
    const float step_length = trace_length / STEP_COUNT;
    // 歩の始まりを画素ごとにずらし、16 歩の縞を目立たなくする。
    const float jitter = InterleavedGradientNoise(position.xy);
    // shortcut: 物の厚みは辿る長さ（下限 0.1 m）と決め打ちする。細い物の裏に影が伸びるときは、厚みを Volume の欄にする。
    const float thickness = max(trace_length, 0.1);
    for (uint i = 0; i < STEP_COUNT; ++i)
    {
        const float3 sample_position = origin + to_light * (step_length * (i + jitter + 0.5));
        const float4 clip = mul(float4(sample_position, 1.0), view_projection);
        if (clip.w <= 0.0)
        {
            break;
        }
        const float2 ndc = clip.xy / clip.w;
        const float2 pixel = float2((ndc.x * 0.5 + 0.5) * width, (0.5 - ndc.y * 0.5) * height);
        if (any(pixel < 0.0) || pixel.x >= width || pixel.y >= height)
        {
            break;
        }
        const float scene_depth = depth_texture.Load(int3(int2(pixel), 0));
        if (scene_depth <= 0.0)
        {
            continue;
        }
        // 深度の比較は、カメラからの距離（clip の w）に直して行う。自分の面で影にならないよう、距離に比例した余裕を取る。
        const float3 scene_position = ReconstructWorld(inverse_view_projection, screen, floor(pixel) + 0.5, scene_depth);
        const float scene_distance = mul(float4(scene_position, 1.0), view_projection).w;
        const float difference = clip.w - scene_distance;
        if (difference > 0.002 * clip.w + 0.01 && difference < thickness)
        {
            return 0.0;
        }
    }
    return 1.0;
}

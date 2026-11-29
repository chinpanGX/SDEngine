// 色のテクスチャの全画素を 1 グループで回り、NaN の画素の数、Inf の画素の数、残りの画素の Rec.709 輝度の平均を書く。
//
// ルート定数: 0 出力（RWByteAddressBuffer。0 に NaN の数、4 に Inf の数、8 に平均輝度の float のビット）の UAV の番号
//             1 色（Texture2D<float4>）の SRV の番号  2 幅  3 高さ
cbuffer Constants : register(b0)
{
    uint output_index;
    uint color_index;
    uint width;
    uint height;
};

static const uint THREAD_COUNT = 256;

groupshared uint shared_nan[THREAD_COUNT];
groupshared uint shared_inf[THREAD_COUNT];
groupshared float shared_sum[THREAD_COUNT];

[numthreads(THREAD_COUNT, 1, 1)]
void CSMain(uint thread : SV_GroupIndex)
{
    Texture2D<float4> color = ResourceDescriptorHeap[color_index];
    const uint pixel_count = width * height;
    uint nan_count = 0;
    uint inf_count = 0;
    float sum = 0.0f;
    for (uint i = thread; i < pixel_count; i += THREAD_COUNT)
    {
        const float3 rgb = color.Load(int3(i % width, i / width, 0)).rgb;
        // 最適化で isnan が消えないように、ビットで見分ける。
        const uint3 magnitude = asuint(rgb) & 0x7FFFFFFFu;
        if (any(magnitude > 0x7F800000u))
        {
            ++nan_count;
        }
        else if (any(magnitude == 0x7F800000u))
        {
            ++inf_count;
        }
        else
        {
            sum += dot(rgb, float3(0.2126f, 0.7152f, 0.0722f));
        }
    }
    shared_nan[thread] = nan_count;
    shared_inf[thread] = inf_count;
    shared_sum[thread] = sum;
    GroupMemoryBarrierWithGroupSync();

    for (uint stride = THREAD_COUNT / 2; stride > 0; stride /= 2)
    {
        if (thread < stride)
        {
            shared_nan[thread] += shared_nan[thread + stride];
            shared_inf[thread] += shared_inf[thread + stride];
            shared_sum[thread] += shared_sum[thread + stride];
        }
        GroupMemoryBarrierWithGroupSync();
    }

    if (thread == 0)
    {
        RWByteAddressBuffer output = ResourceDescriptorHeap[output_index];
        const float mean = pixel_count > 0 ? shared_sum[0] / (float)pixel_count : 0.0f;
        output.Store3(0, uint3(shared_nan[0], shared_inf[0], asuint(mean)));
    }
}

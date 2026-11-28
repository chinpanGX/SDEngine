#ifndef SDENGINE_BOX_PROJECTION_HLSLI
#define SDENGINE_BOX_PROJECTION_HLSLI

// Box Projection（FR-RND-05。HDRP / Unity の BoxProjectedCubemapDirection と同じ考え方）。
// 箱の中の位置 position から direction へ伸ばしたレイが箱から出る点を求め、プローブの位置からその点への向きを返す。
// 戻り値は正規化しない（キューブの引きには向きだけが要る）。箱はワールドの軸に沿う（中心と全体の大きさ）。
float3 BoxProjectDirection(float3 position, float3 direction, float3 box_center, float3 box_size,
                           float3 probe_position)
{
    // 0 割りを避ける。成分が 0 のレイは、その軸では箱から出ない（距離が非常に大きい）。
    const float3 safe_direction = select(abs(direction) < 1e-12, float3(1e-12, 1e-12, 1e-12), direction);
    const float3 box_min = box_center - 0.5 * box_size;
    const float3 box_max = box_center + 0.5 * box_size;
    const float3 first = (box_max - position) / safe_direction;
    const float3 second = (box_min - position) / safe_direction;
    const float3 farthest = max(first, second);
    const float distance_to_exit = min(min(farthest.x, farthest.y), farthest.z);
    return position + direction * distance_to_exit - probe_position;
}

#endif

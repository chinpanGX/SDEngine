#ifndef SDENGINE_BOX_PROJECTION_HLSLI
#define SDENGINE_BOX_PROJECTION_HLSLI

// Box Projection。キューブは 1 点から撮るので、撮った点から離れた面の反射は、そのままの向きで引くとずれる。
// 箱の中の位置 position から direction へ伸ばしたレイが箱から出る点を求め、プローブの位置からその点への向きを返す。
// 戻り値は正規化しない（キューブの引きには向きだけが要る）。箱はワールドの軸に沿う（中心と全体の大きさ）。
// 考え方の出典: Lagarde 2012「Image-based Lighting approaches and parallax-corrected cubemap」（著者のブログの記事）。
// 式は、軸に沿う箱とレイの交差（軸ごとの平面との交点を求め、出る側の最も近いものを取る）から書いた。
float3 BoxProjectDirection(float3 position, float3 direction, float3 box_center, float3 box_size,
                           float3 probe_position)
{
    // 0 割りを避ける。成分が 0 のレイは、その軸では箱から出ない（距離が非常に大きい）。
    const float3 safe_direction = select(abs(direction) < 1e-12, float3(1e-12, 1e-12, 1e-12), direction);
    // 箱の中から出るときに通るのは、軸ごとに、レイの進む側の面だけ。進む側の面までの距離は、反対の面までの
    // 距離より小さくならないので、position が箱の外にあるときも、2 つの面の距離の大きいほうと同じ値になる。
    const float3 half_size = 0.5 * box_size;
    const float3 exit_plane = box_center + select(safe_direction > 0.0, half_size, -half_size);
    const float3 exit_distance = (exit_plane - position) / safe_direction;
    const float distance_to_exit = min(min(exit_distance.x, exit_distance.y), exit_distance.z);
    return position + direction * distance_to_exit - probe_position;
}

#endif

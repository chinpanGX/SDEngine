// Wireframe 表示（FR-SV-08）。PSO の塗りつぶしを線にして、三角形の辺を黒で描く。頂点シェーダは DrawCommon.hlsli の
// VSMain（ルート定数も同じ）。
#include "DrawCommon.hlsli"

float4 PSMain(Interpolants input) : SV_Target
{
    return float4(0, 0, 0, 1);
}

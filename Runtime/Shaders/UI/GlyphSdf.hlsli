#ifndef SDENGINE_UI_GLYPH_SDF_HLSLI
#define SDENGINE_UI_GLYPH_SDF_HLSLI

// 字の距離の画像が表す距離の幅（テクセル）。C++ の GlyphSdf::SPREAD の 2 倍。
static const float GLYPH_SDF_RANGE = 12.0;

// 字の塗る割合。atlas の cell を左上とする、size の画像を読む。
// local は、画像の左上からのテクセルの位置。画像の外は 0。
float GlyphCoverage(Texture2D<float> atlas, uint2 cell, uint2 size, float2 local)
{
    // 微分は、分岐の前に求める。1 テクセルが何画素かを表す。
    const float texel_area = abs(determinant(float2x2(ddx(local), ddy(local))));
    const float pixels_per_texel = 1.0 / sqrt(max(texel_area, 1e-12));

    // サンプラを使わずに、自分で混ぜる。マスの場所が変わっても、同じ画素になるようにするため。
    const float2 position = local - 0.5;
    const float2 base = floor(position);
    const float2 weight = position - base;
    // 隣のマスを読まないよう、画像の中に丸める。
    const int2 limit = int2(size) - 1;
    const int2 near = clamp(int2(base), int2(0, 0), limit);
    const int2 far = clamp(int2(base) + 1, int2(0, 0), limit);
    const int2 origin = int2(cell);
    const float top_left = atlas.Load(int3(origin + near, 0));
    const float top_right = atlas.Load(int3(origin + int2(far.x, near.y), 0));
    const float bottom_left = atlas.Load(int3(origin + int2(near.x, far.y), 0));
    const float bottom_right = atlas.Load(int3(origin + far, 0));
    const float value = lerp(lerp(top_left, top_right, weight.x), lerp(bottom_left, bottom_right, weight.x), weight.y);

    const bool is_inside = all(local >= 0.0) && all(local <= float2(size));
    return is_inside ? saturate((value - 0.5) * GLYPH_SDF_RANGE * pixels_per_texel + 0.5) : 0.0;
}

#endif

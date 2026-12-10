#pragma once

#include <cstdint>
#include <optional>
#include <span>
#include <string_view>

namespace SDEngine
{
    // 画像の中の矩形（画素。左上が原点）。
    struct ImageRect
    {
        uint32_t x = 0;
        uint32_t y = 0;
        uint32_t width = 0;
        uint32_t height = 0;
    };

    // 矩形の中で測った値。色は、sRGB を線形に戻した値（0〜1）。
    struct RegionStats
    {
        // Rec.709 の Y の平均と分散。
        double luminance_mean = 0.0;
        double luminance_variance = 0.0;
        double red_mean = 0.0;
        double green_mean = 0.0;
        double blue_mean = 0.0;
        // 右か下の隣との Y の差が閾値を超える画素の数（縁の段）。
        uint32_t edge_pixel_count = 0;
        // 測った画素の数（画像からはみ出した分を除く）。
        uint32_t pixel_count = 0;
    };

    // 縁とみなす Y の差の既定。
    constexpr double DEFAULT_EDGE_GRADIENT_THRESHOLD = 0.1;

    // 上の行から詰めた RGBA8（sRGB）の画像の、矩形の中を測る。A は使わない。矩形は画像の中に切り詰める。
    // 画像の大きさが合わないのは呼び出し側のバグなので、Check で止める。
    [[nodiscard]] RegionStats MeasureRegion(std::span<const uint8_t> pixels, uint32_t width, uint32_t height,
                                            const ImageRect& rect,
                                            double gradient_threshold = DEFAULT_EDGE_GRADIENT_THRESHOLD);

    // 応答の検査の metric の名前から、測った値を返す。名前を知らなければ nullopt。
    // 「<色>_<色>_ratio」（色は red、green、blue。例: red_green_ratio は R/G）は、色の平均の比。明るさが
    // 変わっても色の寄りを比べられる。分母が 0 なら比にできないので 0 を返す。
    [[nodiscard]] std::optional<double> ReadRegionMetric(const RegionStats& stats, std::string_view metric);

    // 同じ大きさの 2 枚の画像（RGBA8、sRGB）の、矩形の中の Y の差の絶対値の平均を、reference の Y の平均で
    // 割った値（比）。基準の画像との差や、フレームの間の変化を、明るさによらない 1 つの数にする。
    [[nodiscard]] double MeasureRegionDifference(std::span<const uint8_t> pixels, std::span<const uint8_t> reference,
                                                 uint32_t width, uint32_t height, const ImageRect& rect);

    // 応答の検査の期待。「A < B」か「A と B が変わらない」を、相対の閾値で判定する。
    struct ResponseExpectation
    {
        float relative_threshold = 0.05f;
        // true なら、相対の差の絶対値が閾値以内のときに passed（「開けた面は変わらない」のような期待）。
        bool is_unchanged = false;
        // true なら、larger が smaller 以上のときに passed（「高 ≤ 中 ≤ 低」のように、等しくてもよい期待）。
        bool allows_equal = false;
    };

    struct ResponseResult
    {
        bool passed = false;
        // (larger − smaller) を、2 つの絶対値の大きいほうで割った値。両方 0 なら 0。
        double relative_change = 0.0;
    };

    // larger が smaller より、相対の閾値を超えて大きければ passed（is_unchanged なら、差が閾値以内で passed）。
    // 割る数を大きいほうにするのは、smaller が 0（ライトを消した画像など）でも比を出せるようにするため。
    [[nodiscard]] ResponseResult EvaluateResponse(double smaller, double larger,
                                                  const ResponseExpectation& expectation);
}

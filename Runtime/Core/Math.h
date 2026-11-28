#pragma once

#include <cstdint>

namespace SDEngine
{
    struct Float2
    {
        float x = 0;
        float y = 0;
        [[nodiscard]] friend bool operator==(const Float2&, const Float2&) = default;
    };

    // 整数の 2 成分（画素の数、移動量）。
    struct Int2
    {
        int32_t x = 0;
        int32_t y = 0;
        [[nodiscard]] friend bool operator==(const Int2&, const Int2&) = default;
    };

    struct Float3
    {
        float x = 0;
        float y = 0;
        float z = 0;
        [[nodiscard]] friend bool operator==(const Float3&, const Float3&) = default;
    };

    struct Int3
    {
        int32_t x = 0;
        int32_t y = 0;
        int32_t z = 0;
        [[nodiscard]] friend bool operator==(const Int3&, const Int3&) = default;
    };

    struct Double3
    {
        double x = 0;
        double y = 0;
        double z = 0;
        [[nodiscard]] friend bool operator==(const Double3&, const Double3&) = default;
    };

    struct Float4
    {
        float x = 0;
        float y = 0;
        float z = 0;
        float w = 0;
        [[nodiscard]] friend bool operator==(const Float4&, const Float4&) = default;
    };

    // 4 x 4 の行列。行ベクトル、行優先（m[行][列]）。v * World * View * Proj の順に掛ける。
    // 座標系は左手系。DirectXMath の XMMATRIX と同じ並び。
    struct Matrix4x4
    {
        float m[4][4] = {{1, 0, 0, 0}, {0, 1, 0, 0}, {0, 0, 1, 0}, {0, 0, 0, 1}};
        [[nodiscard]] friend bool operator==(const Matrix4x4&, const Matrix4x4&) = default;
    };

    // 軸に平行な箱。何も入れていない箱は、最小が +無限大、最大が -無限大。
    struct Bounds
    {
        Float3 min = {1e30f, 1e30f, 1e30f};
        Float3 max = {-1e30f, -1e30f, -1e30f};

        [[nodiscard]] bool IsEmpty() const noexcept
        {
            return this->min.x > this->max.x;
        }
        void Expand(const Float3& point) noexcept;
        void Expand(const Bounds& other) noexcept;
        [[nodiscard]] friend bool operator==(const Bounds&, const Bounds&) = default;
    };

    // Float3 の演算は、ここにだけ置く（Tests/Check-LocalMath.ps1 が見張る）。
    [[nodiscard]] Float3 Add(const Float3& a, const Float3& b) noexcept;
    [[nodiscard]] Float3 Subtract(const Float3& a, const Float3& b) noexcept;
    [[nodiscard]] Float3 Scale(const Float3& value, float factor) noexcept;
    [[nodiscard]] float Dot(const Float3& a, const Float3& b) noexcept;
    [[nodiscard]] float Length(const Float3& value) noexcept;
    // 長さが epsilon 以下なら fallback を返す。それ以外は各成分を長さで割る。
    [[nodiscard]] Float3 Normalize(const Float3& value, const Float3& fallback, float epsilon = 0.0f) noexcept;

    // a を先に、b を後に適用する（行ベクトル: v * a * b）。
    [[nodiscard]] Matrix4x4 Multiply(const Matrix4x4& a, const Matrix4x4& b) noexcept;
    [[nodiscard]] Matrix4x4 Transpose(const Matrix4x4& matrix) noexcept;
    [[nodiscard]] Matrix4x4 MakeTranslation(const Float3& translation) noexcept;
    [[nodiscard]] Matrix4x4 MakeScaling(const Float3& scale) noexcept;
    // クォータニオン（x, y, z, w）の回転。
    [[nodiscard]] Matrix4x4 MakeRotation(const Float4& quaternion) noexcept;

    // forward の向きを向く回転のクォータニオン。up は上の目安（forward と平行でないこと）。
    [[nodiscard]] Float4 MakeLookRotation(const Float3& forward, const Float3& up) noexcept;

    // 太陽（Directional Light）の +Z（光の進む向き）を -to_sun に向ける回転。上の基準は +Y で、-to_sun が +Y
    // とほぼ平行な ときだけ +Z にする（この切り替えの閾値は、影のライトのビューと Time Of Day
    // の回転で共通）。
    [[nodiscard]] Float4 MakeSunLightRotation(const Float3& to_sun) noexcept;

    // 左手系の視点の行列（カメラは +Z を向く）。
    [[nodiscard]] Matrix4x4 MakeLookAtLH(const Float3& eye, const Float3& target, const Float3& up) noexcept;
    // 左手系の Reverse-Z の透視投影（near が深度 1、far が深度 0）。fov_y はラジアン。
    [[nodiscard]] Matrix4x4 MakePerspectiveReverseZ(float fov_y, float aspect, float near_plane,
                                                    float far_plane) noexcept;

    // 点を変換する（w = 1。射影はしない）。
    [[nodiscard]] Float3 TransformPoint(const Float3& point, const Matrix4x4& matrix) noexcept;
    // 箱の 8 つの角を変換して、それを囲む箱を返す。空の箱は空のまま。
    [[nodiscard]] Bounds TransformBounds(const Bounds& bounds, const Matrix4x4& matrix) noexcept;

    // glTF（右手系、列ベクトル、列優先の 16 個の float）の行列を、このエンジンの左手系（Z を反転）、
    // 行ベクトルの行列にする。
    [[nodiscard]] Matrix4x4 FromGltfMatrix(const float column_major[16]) noexcept;
    // glTF のノードの移動、回転（クォータニオン）、拡大縮小から、同じ形の行列を作る。
    [[nodiscard]] Matrix4x4 FromGltfTrs(const Float3& translation, const Float4& rotation,
                                        const Float3& scale) noexcept;
}

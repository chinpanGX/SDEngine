#pragma once

#include <array>
#include <cstdint>
#include <filesystem>
#include <string>
#include <string_view>

#include "Core/Reflection/ValueTypes.h"
#include "Core/Result.h"

namespace SDEngine::Asset
{
    inline constexpr uint32_t LAYER_COUNT = 32;
    inline constexpr float MIN_FIXED_TIMESTEP = 0.001f;
    // Unity の Maximum Allowed Timestep と同じ値。FixedStepClock::MAX_FRAME_SECONDS
    // と同じなので、一番大きい刻みでも、重いフレームに 1 回は動く。
    inline constexpr float MAX_FIXED_TIMESTEP = 0.3333333f;

    // 全部のレイヤーが当たる組。
    [[nodiscard]] std::array<uint32_t, LAYER_COUNT> MakeFullLayerCollisionMatrix();
    // 組み込みのレイヤーの名前（エディタの TagLayerDefaults.NamedLayers と同じ表）。名前の無い番号は空の文字列。
    [[nodiscard]] std::array<std::string, LAYER_COUNT> MakeDefaultLayerNames();

    // 物理の設定（Unity の Physics、Time、Tags and Layers の、使う項目）。既定の値は、新しく作ったアセットと、
    // アセットが無いときの値。エディタの PhysicsManagerSettings と同じ表を持つ。
    struct PhysicsManagerSettings
    {
        Vector3 gravity{0.0f, -9.81f, 0.0f};
        float fixed_timestep = 0.02f;
        // 添字が片方のレイヤー、ビットがもう片方のレイヤー。立っていれば当たる。
        std::array<uint32_t, LAYER_COUNT> layer_collision_matrix = MakeFullLayerCollisionMatrix();
        std::array<std::string, LAYER_COUNT> layer_names = MakeDefaultLayerNames();

        // 両方の向きが立っているときだけ真。手で書いたファイルの片方だけが切でも、体の順で結果が変わらないようにする。
        [[nodiscard]] bool CanLayersCollide(uint32_t a, uint32_t b) const;

        [[nodiscard]] bool operator==(const PhysicsManagerSettings&) const = default;
    };

    struct PhysicsManagerError
    {
        std::string message;
    };

    // 物理の設定（PhysicsManager.asset）の YAML を読む。無い項目と空の項目は既定の値、範囲の外の刻みは範囲に収める。
    // 最上位の鍵が PhysicsManager でないとき、YAML として読めないとき、項目の値が読めないときは PhysicsManagerError。
    // 決まりは、エディタの PhysicsManagerAssetSerializer と同じにする（違うと、エディタの表示と動きが違うため）。
    [[nodiscard]] Result<PhysicsManagerSettings, PhysicsManagerError> LoadPhysicsManager(std::string_view yaml);

    [[nodiscard]] Result<PhysicsManagerSettings, PhysicsManagerError> LoadPhysicsManagerFile(
        const std::filesystem::path& path);
}

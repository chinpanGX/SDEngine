#pragma once

#include <cstdint>
#include <stdexcept>
#include <string>
#include <vector>

#include "Core/Reflection/ValueTypes.h"

// テストの exe の中だけで登録するコンポーネント（登録は TestComponents.cpp）。
enum class TestMode : int32_t
{
    Off,
    On,
};

struct TestLamp
{
    TestMode mode = TestMode::On;
    float intensity = 1.5f;
    int32_t count = 3;
    float spot_angle = 30.0f;
};

// YAML の値の書き方（ベクトル、色、文字列、参照）を確かめるためのコンポーネント。
struct TestPose
{
    bool enabled = true;
    SDEngine::Vector3 position{1.0f, 2.0f, 3.0f};
    SDEngine::Quaternion rotation;
    SDEngine::Color tint{0.5f, 0.25f, 0.125f, 1.0f};
    std::string label = "pose";
    SDEngine::EntityRef target;
    SDEngine::AssetRef texture;
    SDEngine::AssetRef material;
};

// 曲線、色の変化、値の決め方、色の決め方の、保存と同期を確かめるためのコンポーネント。
struct TestParticleValues
{
    SDEngine::Curve fade;
    SDEngine::Gradient ramp;
    SDEngine::MinMaxCurve amount{.scalar = 5.0f};
    SDEngine::MinMaxGradient tint;
    std::vector<SDEngine::MinMaxCurve> amounts;
};

// コピーと移動が、スイッチが入っているあいだだけ例外を投げる印（読み込みの境目が例外を Result
// に変えることを確かめる）。
struct TestThrowOnCopy
{
    static inline bool enabled = false;

    TestThrowOnCopy() = default;
    TestThrowOnCopy(const TestThrowOnCopy&)
    {
        Throw();
    }
    TestThrowOnCopy(TestThrowOnCopy&&)
    {
        Throw();
    }
    TestThrowOnCopy& operator=(const TestThrowOnCopy&) = default;
    TestThrowOnCopy& operator=(TestThrowOnCopy&&) = default;

  private:
    static void Throw()
    {
        if (enabled)
        {
            throw std::runtime_error("TestFragile のコピーで投げた例外");
        }
    }
};

struct TestFragile
{
    int32_t value = 0;
    TestThrowOnCopy trap;
};

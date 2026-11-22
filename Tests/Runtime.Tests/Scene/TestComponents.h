#pragma once

#include <cstdint>
#include <string>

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

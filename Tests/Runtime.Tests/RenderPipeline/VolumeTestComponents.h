#pragma once

#include <cstdint>

#include "Core/Reflection/ValueTypes.h"
#include "RenderPipeline/Volume/VolumeComponent.h"
#include "RenderPipeline/Volume/VolumeParameter.h"

// テストの exe の中だけで登録するオーバーライド（登録は VolumeTestComponents.cpp）。
// 9 種類のパラメータをすべて 1 つずつ持つ。
enum class TestVolumeQuality : int32_t
{
    Low,
    High,
    Ultra,
};

struct TestVolumeAll : SDEngine::RenderPipeline::VolumeComponent
{
    SDEngine::RenderPipeline::FloatParameter float_value{1.0f};
    SDEngine::RenderPipeline::ClampedFloatParameter clamped_value{0.5f, 0.0f, 2.0f};
    SDEngine::RenderPipeline::MinFloatParameter floor_value{3.0f, 1.0f};
    SDEngine::RenderPipeline::ColorParameter tint{SDEngine::Color{0.1f, 0.2f, 0.3f, 1.0f}, true, true};
    SDEngine::RenderPipeline::BoolParameter flag{false};
    SDEngine::RenderPipeline::EnumParameter<TestVolumeQuality> quality{TestVolumeQuality::High};
    SDEngine::RenderPipeline::TextureParameter mask{"Assets/Default.png"};
    SDEngine::RenderPipeline::CurveParameter response;
    SDEngine::RenderPipeline::Vector2Parameter center{SDEngine::Vector2{0.5f, 0.5f}};
};

struct TestVolumeSecond : SDEngine::RenderPipeline::VolumeComponent
{
    SDEngine::RenderPipeline::FloatParameter strength{0.0f};
};

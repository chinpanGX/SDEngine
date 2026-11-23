#pragma once

#include <cstdint>

#include <DirectXMath.h>

#include "Core/Guid.h"
#include "Core/Reflection/ValueTypes.h"

namespace SDEngine::RenderPipeline
{
    class VolumeProfile;

    enum class VolumeMode : int32_t
    {
        Global,
        Local,
    };

    enum class VolumeShape : int32_t
    {
        Box,
        Sphere,
    };

    // Volume 1 つ分の入力。Scene に依存しない（RenderPipeline は Scene を参照しない。Runtime.exe が作って渡す）。
    struct VolumeInput
    {
        // Volume のエンティティの GUID（Rendering Debugger の Volume パネルが、名前を引く。FR-DBG-06）。ブレンドは
        // 読まない。名前の文字列を持たないのは、毎フレームの確保を避けるため（NFR-11）。
        Guid entity;
        VolumeMode mode = VolumeMode::Global;
        VolumeShape shape = VolumeShape::Box;
        // ローカル空間の形状。Box は center と size、Sphere は center と radius（D-VOL-12）。
        Vector3 center;
        Vector3 size{1.0f, 1.0f, 1.0f};
        float radius = 0.5f;
        // 行ベクトルの並び（v * M）のワールド行列。回転と拡大も形状の距離に含める。
        DirectX::XMFLOAT4X4 local_to_world{1.0f, 0.0f, 0.0f, 0.0f, 0.0f, 1.0f, 0.0f, 0.0f,
                                           0.0f, 0.0f, 1.0f, 0.0f, 0.0f, 0.0f, 0.0f, 1.0f};
        float blend_distance = 0.0f;
        float weight = 1.0f;
        float priority = 0.0f;
        // Volume のエンティティの Layer（0〜31）。
        uint32_t layer = 0;
        // コンポーネントの有効チェック（D-EDT-17）。
        bool enabled = true;
        // Volume が持つのではなく、呼び出し側が持つ Profile を指す。無いときは null。
        const VolumeProfile* profile = nullptr;
        // Volume が有効になった順。同じ priority の並びを決める（13_Volume §3.2）。
        uint32_t registration_order = 0;
        // ID バッファのアイコンに書くエンティティの番号（0 は無し。FR-SV-04）。ブレンドは読まない。
        uint32_t entity_index = 0;
        // エディタで選んでいる Volume か（ギズモを強調する。FR-SV-07）。ブレンドは読まない。
        bool selected = false;
    };
}

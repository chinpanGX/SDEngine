#pragma once

#include <cstdint>

namespace SDEngine
{
    // シーンの YAML のクラス ID。Unity にある型は Unity の番号、無い型は Script（114）。
    // 114 のドキュメントの最上位の鍵は MonoBehaviour: になる。
    enum class ClassId : int32_t
    {
        GameObject = 1,
        Transform = 4,
        Camera = 20,
        Material = 21,
        MeshRenderer = 23,
        MeshFilter = 33,
        SkinnedMeshRenderer = 137,
        RenderSettings = 104,
        Light = 108,
        Rigidbody = 54,
        AudioListener = 81,
        AudioSource = 82,
        ParticleSystem = 198,
        ParticleSystemRenderer = 199,
        MeshCollider = 64,
        BoxCollider = 65,
        SphereCollider = 135,
        CapsuleCollider = 136,
        CharacterController = 143,
        ReflectionProbe = 215,
        Canvas = 223,
        RectTransform = 224,
        Script = 114,
    };
}

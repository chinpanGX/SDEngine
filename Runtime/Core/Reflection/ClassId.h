#pragma once

#include <cstdint>

namespace SDEngine
{
    // シーンの YAML のクラス ID（D-ENG-59 (A)）。Unity にある型は Unity の番号、無い型は Script（114）。
    // 114 のドキュメントの最上位の鍵は MonoBehaviour: （D-ENG-61 (3)）。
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
        ReflectionProbe = 215,
        Script = 114,
    };
}

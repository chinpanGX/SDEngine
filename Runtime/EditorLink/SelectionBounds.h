#pragma once

#include <functional>
#include <optional>
#include <span>

#include "Asset/ModelData.h"
#include "Core/Guid.h"
#include "Core/Math.h"
#include "Core/Reflection/ValueTypes.h"
#include "Scene/Scene.h"

namespace SDEngine::EditorLink
{
    // メッシュの参照から、メッシュのローカルの箱を引く関数。引けなければ std::nullopt。
    using MeshBoundsFunction = std::function<std::optional<Bounds>(const AssetRef& mesh)>;

    // メッシュ（全プリミティブの全頂点）のローカルの箱。頂点が無ければ空の箱。
    [[nodiscard]] Bounds ComputeMeshLocalBounds(const Asset::MeshData& mesh);

    // 選択物の箱（FR-SV-03 の F と、ギズモの
    // Center）。メッシュ（MeshFilter）を持つエンティティは、メッシュのローカルの箱を ワールドの
    // Transform（LocalToWorld）で変換した箱。メッシュを持たない、またはメッシュを引けないエンティティは、位置を中心にした
    // 1 m の立方体。複数選択は、全員の箱を合わせた箱。Scene に無い GUID は飛ばし、1 つも無ければ空の箱。
    [[nodiscard]] Bounds ComputeSelectionBounds(Scene::Scene& scene, std::span<const Guid> selection,
                                                const MeshBoundsFunction& mesh_bounds);
}

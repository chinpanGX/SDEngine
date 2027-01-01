using System.Numerics;
using System.Text.Json.Nodes;
using SDEngine.Editor.Core.Data;
using SDEngine.Editor.Core.Undo;

namespace SDEngine.Editor.Core.Inspector;

/// <summary>
/// Mesh Collider を使えない組の警告の文。ランタイムが Console に書く理由と、同じ条件、同じ順、同じ文にする。
/// 値はシーンのデータから読む。再生中の値は見ない。
/// </summary>
internal static class MeshColliderNotice
{
    public const string TypeName = "MeshCollider";
    public const string TriangleTrigger = "Convex がオフの Mesh Collider は、Trigger にできない";
    public const string TriangleOnDynamic = "Convex がオフの Mesh Collider は、Is Kinematic がオフの Rigidbody に使えない";
    private const string Rigidbody = "Rigidbody";

    /// <summary>警告の文。使える組、無効な Collider、Mesh Collider の無いエンティティでは空。</summary>
    public static string Find(SceneDocument scene, EntityId entity)
    {
        if (scene.Find(entity) is not { } data || data.FindComponent(TypeName) is not { } collider)
        {
            return "";
        }
        if (!IsOn(collider, "enabled") || IsOn(collider, "convex"))
        {
            return "";
        }
        if (IsOn(collider, "isTrigger"))
        {
            return TriangleTrigger;
        }
        // 体の持ち主は、自分か、いちばん近い祖先の、使える Rigidbody。ランタイムは、使えない Rigidbody を飛ばす。
        for (var current = data; current is not null; current = current.Parent is { } parent ? scene.Find(parent) : null)
        {
            if (current.FindComponent(Rigidbody) is { } body && IsUsable(scene, current, body))
            {
                return IsOn(body, "isKinematic") ? "" : TriangleOnDynamic;
            }
        }
        return "";
    }

    // 数でない値は調べない。シーンの読み書きと値の検査が、有限の数だけを通すため。
    private static bool IsUsable(SceneDocument scene, EntityData entity, ComponentData body)
    {
        if (!SchemaValueCheck.TryGetNumber(body.Get("mass"), out var mass) || !(mass > 0))
        {
            return false;
        }
        var world = Matrix4x4.Identity;
        for (var current = entity.Parent; current is { } id && scene.Find(id) is { } data; current = data.Parent)
        {
            world *= ReparentCommand.LocalMatrix(data);
        }
        // つぶれた親の下では、体の位置と回転を親のローカルに戻せない。
        var determinant = world.GetDeterminant();
        return float.IsFinite(determinant) && determinant != 0;
    }

    private static bool IsOn(ComponentData component, string field)
    {
        return component.Get(field) is JsonValue value && value.TryGetValue<bool>(out var isOn) && isOn;
    }
}

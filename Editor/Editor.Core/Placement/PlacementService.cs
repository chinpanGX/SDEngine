using System.Numerics;
using SDEngine.Editor.Core.Data;
using SDEngine.Editor.Core.SceneView;

namespace SDEngine.Editor.Core.Placement;

/// <summary>
/// 作成メニューで作るものの位置を決める（FR-PLC-01）。位置は、Scene View の注視点（<see cref="ViewCameraState"/> が最後に受け取った
/// <c>ViewCamera</c> の値）。ランタイムが止まっていても、記録は残っているので、最後に受け取った注視点になる。一度も受け取っていなければ原点。
/// 親の下に作るときは、ワールドの位置が注視点になるように、親のワールド行列の逆行列でローカルの位置にする。
/// </summary>
public sealed class PlacementService
{
    private readonly ViewCameraState _cameraState;
    private readonly int _viewId;

    public PlacementService(ViewCameraState cameraState, int viewId = SceneViewViewModel.SceneViewId)
    {
        ArgumentNullException.ThrowIfNull(cameraState);
        _cameraState = cameraState;
        _viewId = viewId;
    }

    /// <summary>作るもののワールドの位置: 最後に受け取った注視点。一度も受け取っていなければ原点。</summary>
    public Vector3 WorldPosition()
    {
        return _cameraState.LastCamera(_viewId)?.Pivot ?? Vector3.Zero;
    }

    /// <summary>
    /// <paramref name="parent"/> の子として作るときの、Transform の <c>localPosition</c>。親が無い（null、シーンに無い）ときは
    /// ワールドの位置のまま。親のワールド行列が逆行列を持たない（拡大が 0 の軸がある）ときも、ワールドの位置のままにする。
    /// </summary>
    public Vector3 LocalPosition(SceneDocument document, EntityId? parent)
    {
        ArgumentNullException.ThrowIfNull(document);
        var world = WorldPosition();
        if (parent is not { } parentId || !document.Contains(parentId))
        {
            return world;
        }
        return Matrix4x4.Invert(WorldMatrix(document, parentId), out var inverse) ? Vector3.Transform(world, inverse) : world;
    }

    // 自分から根へ、ローカル行列を左から順にかける（System.Numerics の行ベクトルの規約。world = local * parentWorld）。
    // Transform の無いエンティティは単位行列として扱う。
    private static Matrix4x4 WorldMatrix(SceneDocument document, EntityId id)
    {
        var world = Matrix4x4.Identity;
        for (EntityId? current = id; current is { } entityId; current = document.Find(entityId)?.Parent)
        {
            if (document.Find(entityId)?.FindComponent(TransformView.TypeName) is { } data)
            {
                var transform = new TransformView(data);
                world *= Matrix4x4.CreateScale(transform.LocalScale)
                    * Matrix4x4.CreateFromQuaternion(transform.LocalRotation)
                    * Matrix4x4.CreateTranslation(transform.LocalPosition);
            }
        }
        return world;
    }
}
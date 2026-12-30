using System.Numerics;
using System.Text.Json.Nodes;
using SDEngine.Editor.Core.Data;
using SDEngine.Editor.Core.Mathematics;

namespace SDEngine.Editor.Core.Inspector;

/// <summary>
/// Rect Transform の親の四角の大きさを、シーンのデータから求める。
/// ランタイムの配置の結果を読まないのは、切断中も編集でき、直前の編集がすぐ効くようにするため。
/// </summary>
public static class UiParentSize
{
    private const string CanvasType = "Canvas";
    private const string CanvasScalerType = "CanvasScaler";
    private const string ScaleWithScreenSize = "ScaleWithScreenSize";
    private const string RenderModeField = "renderMode";
    private const string WorldSpace = "WorldSpace";

    /// <summary>
    /// entity の親の四角の大きさ。根の Canvas は、画面の大きさ ÷ 倍率。途中の親は、根の Canvas から順に求める。
    /// World Space の根の Canvas は、画面と Canvas Scaler を見ずに、Size Delta をそのまま大きさにする。
    /// 親が無い、または親が Rect Transform を持たないときは (0, 0)。
    /// </summary>
    public static Vector2 Compute(SceneDocument scene, EntityId entity, Vector2 screen)
    {
        return scene.Find(entity)?.Parent is { } parent ? RectSize(scene, parent, screen) : Vector2.Zero;
    }

    /// <summary>自分に Canvas があり、祖先のどれにも Canvas が無ければ真。子孫の Canvas は、普通の Rect Transform として扱う。</summary>
    public static bool IsRootCanvas(SceneDocument scene, EntityId entity)
    {
        if (scene.Find(entity) is not { } data || data.FindComponent(CanvasType) is null)
        {
            return false;
        }
        for (var parent = data.Parent; parent is { } id && scene.Find(id) is { } ancestor; parent = ancestor.Parent)
        {
            if (ancestor.FindComponent(CanvasType) is not null)
            {
                return false;
            }
        }
        return true;
    }

    /// <summary>
    /// 根の Canvas で、Render Mode が World Space なら真。
    /// Render Mode がデータに無い（古いシーン、古いランタイムの型情報）ときは、画面の UI として扱う。
    /// </summary>
    public static bool IsWorldSpaceRoot(SceneDocument scene, EntityId entity)
    {
        return IsRootCanvas(scene, entity)
            && ReadString(scene.Find(entity)!.FindComponent(CanvasType)!, RenderModeField) == WorldSpace;
    }

    private static Vector2 RectSize(SceneDocument scene, EntityId entity, Vector2 screen)
    {
        if (scene.Find(entity) is not { } data)
        {
            return Vector2.Zero;
        }
        if (IsRootCanvas(scene, entity))
        {
            if (!IsWorldSpaceRoot(scene, entity))
            {
                return screen / CanvasScale(data, screen);
            }
            return data.FindComponent(RectTransformView.TypeName) is { } root ? new RectTransformView(root).Values.SizeDelta : Vector2.Zero;
        }
        if (data.FindComponent(RectTransformView.TypeName) is not { } rect)
        {
            return Vector2.Zero;
        }
        return RectTransformMath.Size(new RectTransformView(rect).Values, Compute(scene, entity, screen));
    }

    // Canvas Scaler が無い、無効、Constant Pixel Size のときは 1。
    private static float CanvasScale(EntityData canvas, Vector2 screen)
    {
        if (canvas.FindComponent(CanvasScalerType) is not { } scaler
            || (scaler.Get("enabled") is JsonValue enabled && enabled.TryGetValue<bool>(out var on) && !on)
            || ReadString(scaler, "uiScaleMode") != ScaleWithScreenSize)
        {
            return 1f;
        }
        var reference = JsonVectors.Read(scaler.Get("referenceResolution"), 2, [1920, 1080]);
        var match = SchemaValueCheck.TryGetNumber(scaler.Get("matchWidthOrHeight"), out var number) ? (float)number : 0f;
        return RectTransformMath.CanvasScale(screen, new Vector2(reference[0], reference[1]), match);
    }

    private static string? ReadString(ComponentData data, string field)
    {
        return data.Get(field) is JsonValue value && value.TryGetValue<string>(out var text) ? text : null;
    }
}

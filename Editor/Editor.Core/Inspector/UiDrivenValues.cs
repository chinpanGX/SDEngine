using System.Text.Json.Nodes;
using SDEngine.Editor.Core.Data;

namespace SDEngine.Editor.Core.Inspector;

/// <summary>並べる部品が決めている Rect Transform の値。番号はランタイムの印と同じ。</summary>
[Flags]
public enum UiDrivenFields
{
    None = 0,
    PositionX = 1,
    PositionY = 2,
    Width = 4,
    Height = 8,
}

/// <summary>
/// Rect Transform のどの値を、どの部品（親の Layout Group、自分の Content Size Fitter）が決めるかを、シーンのデータから求める。
/// ランタイムの結果を待たないのは、切断中も欄を止めるため。条件は、ランタイムの配置と同じにする。
/// </summary>
public static class UiDrivenValues
{
    private const string CanvasType = "Canvas";
    private const string GridType = "GridLayoutGroup";
    private const string FitterType = "ContentSizeFitter";
    private const string Unconstrained = "Unconstrained";

    // ランタイムが親の部品を選ぶ順。
    private static readonly string[] GroupTypes = ["HorizontalLayoutGroup", "VerticalLayoutGroup", GridType];

    /// <summary>
    /// 決められる値と、決めている部品の型名（重なりは無い）。エンティティが無い、Rect Transform が無い、
    /// 祖先に Canvas が無い（根の Canvas を含む）ときは、何も決められない。
    /// </summary>
    public static (UiDrivenFields Fields, IReadOnlyList<string> Sources) Compute(SceneDocument scene, EntityId entity)
    {
        if (scene.Find(entity) is not { } data || data.FindComponent(RectTransformView.TypeName) is null || !HasCanvasAncestor(scene, data))
        {
            return (UiDrivenFields.None, []);
        }
        var fields = UiDrivenFields.None;
        var sources = new List<string>();
        var isGrid = false;
        if (FindDrivingGroup(scene, data) is { } group)
        {
            fields |= UiDrivenFields.PositionX | UiDrivenFields.PositionY;
            isGrid = group.TypeName == GridType;
            if (isGrid || ReadBool(group, "childControlWidth", false))
            {
                fields |= UiDrivenFields.Width;
            }
            if (isGrid || ReadBool(group, "childControlHeight", false))
            {
                fields |= UiDrivenFields.Height;
            }
            sources.Add(group.TypeName);
        }
        if (data.FindComponent(FitterType) is { } fitter && ReadBool(fitter, "enabled", true))
        {
            var fitted = UiDrivenFields.None;
            // Grid は、高さの段で幅も Cell Size に入れ直す。そのため、Grid の子の幅だけは、この部品が決めない。
            if (!isGrid && ReadString(fitter, "horizontalFit") != Unconstrained)
            {
                fitted |= UiDrivenFields.Width;
            }
            if (ReadString(fitter, "verticalFit") != Unconstrained)
            {
                fitted |= UiDrivenFields.Height;
            }
            // 親の Layout Group が同じ軸を決めていても、ランタイムは親が置いたあとに、この部品の大きさで差し替える。
            if (fitted != UiDrivenFields.None)
            {
                fields |= fitted;
                sources.Add(FitterType);
            }
        }
        return (fields, sources);
    }

    /// <summary>
    /// 祖先のどれかの幅か高さを、部品が決めていれば真。直接の親だけを見ないのは、伸びるアンカーの親の大きさが、その親の大きさで変わるため。
    /// エンティティが無いときと、Canvas の外では偽。
    /// </summary>
    public static bool IsParentSizeDriven(SceneDocument scene, EntityId entity)
    {
        for (var parent = scene.Find(entity)?.Parent; parent is { } id && scene.Find(id) is { } ancestor; parent = ancestor.Parent)
        {
            if ((Compute(scene, id).Fields & (UiDrivenFields.Width | UiDrivenFields.Height)) != UiDrivenFields.None)
            {
                return true;
            }
        }
        return false;
    }

    // 自分を並べる親の部品。並べない子（非アクティブ、Ignore Layout）と、有効な部品の無い親では null。
    // 根の Canvas は画面を四角に使うので、Rect Transform が無くても子を並べる。
    private static ComponentData? FindDrivingGroup(SceneDocument scene, EntityData data)
    {
        if (data.Parent is not { } parentId || scene.Find(parentId) is not { } parent
            || (parent.FindComponent(RectTransformView.TypeName) is null && !UiParentSize.IsRootCanvas(scene, parentId)))
        {
            return null;
        }
        if (data.FindComponent(EntityInfoView.TypeName) is { } info && !new EntityInfoView(info).IsActive)
        {
            return null;
        }
        if (data.FindComponent("LayoutElement") is { } element && ReadBool(element, "enabled", true) && ReadBool(element, "ignoreLayout", false))
        {
            return null;
        }
        return GroupTypes.Select(parent.FindComponent).FirstOrDefault(group => group is not null && ReadBool(group, "enabled", true));
    }

    // Canvas の enabled は見ない。無効な Canvas でも、ランタイムは配置を計算する。
    private static bool HasCanvasAncestor(SceneDocument scene, EntityData data)
    {
        for (var parent = data.Parent; parent is { } id && scene.Find(id) is { } ancestor; parent = ancestor.Parent)
        {
            if (ancestor.FindComponent(CanvasType) is not null)
            {
                return true;
            }
        }
        return false;
    }

    private static bool ReadBool(ComponentData data, string field, bool fallback)
    {
        return data.Get(field) is JsonValue value && value.TryGetValue<bool>(out var flag) ? flag : fallback;
    }

    private static string? ReadString(ComponentData data, string field)
    {
        return data.Get(field) is JsonValue value && value.TryGetValue<string>(out var text) ? text : null;
    }
}

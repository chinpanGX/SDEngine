using System.Numerics;
using System.Text.Json.Nodes;
using SDEngine.Editor.Core.Data;
using SDEngine.Editor.Core.GameView;
using SDEngine.Editor.Core.Inspector.Fields;
using SDEngine.Editor.Core.Inspector.Rows;
using SDEngine.Editor.Core.Mathematics;
using SDEngine.Editor.Core.Prefab;
using SDEngine.Editor.Core.Registration;
using SDEngine.Editor.Core.Undo;

namespace SDEngine.Editor.Core.Inspector;

/// <summary>
/// Rect Transform の手書きの Inspector（窓口は <see cref="RectTransformView"/>）。操作は Unity と同じ。
/// アンカーのプリセット、横と縦の行、Anchor Min、Anchor Max、Pivot を出す。
/// 横と縦の行は、アンカーが伸ばす形（最小と最大が違う）の軸では、端からの距離（Left、Right、Top、Bottom）に替わる。
/// アンカーと Pivot の編集は、見た目の四角を保つように位置と大きさを直す。1 回の操作は Undo 1 回。
/// </summary>
/// <remarks>
/// 根の Canvas（祖先に Canvas の無い Canvas）の Rect Transform は、配置に値を使わないので、編集できないようにする。
/// 再生中の値は表示しない（Transform の欄と同じ）。編集は、いつもデータの値を元にする。
/// </remarks>
[CustomEditor(TypeName)]
public sealed class RectTransformEditorViewModel : ICustomComponentEditor
{
    public const string TypeName = RectTransformView.TypeName;

    private const string CanvasType = "Canvas";
    private static readonly string[] HorizontalPaths = ["anchoredPosition.x", "sizeDelta.x"];
    private static readonly string[] VerticalPaths = ["anchoredPosition.y", "sizeDelta.y"];

    private readonly ComponentData _data;
    private readonly RectTransformView _view;
    private readonly ComponentEditContext? _context;
    private readonly TransformVectorRowViewModel[] _vectorRows;

    // 行ごとに、伸ばさない軸の欄の組と、伸ばす軸の欄の組を持つ。行は作り直さず、出す組だけを替える。
    private readonly VectorComponentViewModel[] _horizontalPosition;
    private readonly VectorComponentViewModel[] _horizontalOffsets;
    private readonly VectorComponentViewModel[] _verticalPosition;
    private readonly VectorComponentViewModel[] _verticalOffsets;

    public RectTransformEditorViewModel(ComponentData data, ComponentEditContext? context)
    {
        _data = data;
        _view = new RectTransformView(data);
        _context = context;

        const string id = $"Inspector.{TypeName}";
        _horizontalPosition =
        [
            Field("Pos X", $"{id}.Horizontal.PosX", v => v.AnchoredPosition.X, (v, x) => v with { AnchoredPosition = v.AnchoredPosition with { X = x } }),
            Field("Width", $"{id}.Horizontal.Width", v => v.SizeDelta.X, (v, x) => v with { SizeDelta = v.SizeDelta with { X = x } }),
        ];
        _horizontalOffsets =
        [
            Field("Left", $"{id}.Horizontal.Left", v => RectTransformMath.Offsets(v).Left, (v, x) => WithOffsetsX(v, o => o with { Left = x })),
            Field("Right", $"{id}.Horizontal.Right", v => RectTransformMath.Offsets(v).Right, (v, x) => WithOffsetsX(v, o => o with { Right = x })),
        ];
        _verticalPosition =
        [
            Field("Pos Y", $"{id}.Vertical.PosY", v => v.AnchoredPosition.Y, (v, y) => v with { AnchoredPosition = v.AnchoredPosition with { Y = y } }),
            Field("Height", $"{id}.Vertical.Height", v => v.SizeDelta.Y, (v, y) => v with { SizeDelta = v.SizeDelta with { Y = y } }),
        ];
        _verticalOffsets =
        [
            Field("Top", $"{id}.Vertical.Top", v => RectTransformMath.Offsets(v).Top, (v, y) => WithOffsetsY(v, o => o with { Top = y })),
            Field("Bottom", $"{id}.Vertical.Bottom", v => RectTransformMath.Offsets(v).Bottom, (v, y) => WithOffsetsY(v, o => o with { Bottom = y })),
        ];

        Preset = new AnchorPresetRowViewModel(
            () => AnchorPresets.Find(_view.Values.AnchorMin, _view.Values.AnchorMax)?.Name ?? "Custom", SelectPreset);
        Horizontal = new TransformVectorRowViewModel(
            "Horizontal", "Horizontal", $"{id}.Horizontal", _horizontalPosition,
            () => IsOverridden(HorizontalPaths), apply => _context?.ChangePrefabOverrides(TypeName, HorizontalPaths, apply));
        Vertical = new TransformVectorRowViewModel(
            "Vertical", "Vertical", $"{id}.Vertical", _verticalPosition,
            () => IsOverridden(VerticalPaths), apply => _context?.ChangePrefabOverrides(TypeName, VerticalPaths, apply));
        AnchorMin = AxisRow(
            "Anchor Min", RectTransformView.AnchorMinField, v => v.AnchorMin,
            (v, min) => RectTransformMath.WithAnchors(v, Vector2.Min(Clamp01(min), v.AnchorMax), v.AnchorMax, ParentSize()));
        AnchorMax = AxisRow(
            "Anchor Max", RectTransformView.AnchorMaxField, v => v.AnchorMax,
            (v, max) => RectTransformMath.WithAnchors(v, v.AnchorMin, Vector2.Max(Clamp01(max), v.AnchorMin), ParentSize()));
        Pivot = AxisRow("Pivot", RectTransformView.PivotField, v => v.Pivot, WithPivot);

        _vectorRows = [Horizontal, Vertical, AnchorMin, AnchorMax, Pivot];
        Rows = [Preset, .. _vectorRows];
        ShowAxisModes();
        UpdateEnabled();
        if (_context is not null)
        {
            _context.Scene.Changed += OnSceneChanged;
        }
    }

    public IReadOnlyList<InspectorRowViewModel> Rows { get; }

    public AnchorPresetRowViewModel Preset { get; }

    /// <summary>Pos X と Width。横に伸ばすアンカーでは Left と Right。</summary>
    public TransformVectorRowViewModel Horizontal { get; }

    /// <summary>Pos Y と Height。縦に伸ばすアンカーでは Top と Bottom。</summary>
    public TransformVectorRowViewModel Vertical { get; }

    public TransformVectorRowViewModel AnchorMin { get; }

    public TransformVectorRowViewModel AnchorMax { get; }

    public TransformVectorRowViewModel Pivot { get; }

    /// <summary>
    /// アンカーをプリセットの値にする。<paramref name="alignToParent"/> が偽なら見た目の四角を保ち、
    /// 真なら位置と大きさも親の端（伸ばす軸は親の大きさ）に合わせる。
    /// </summary>
    public void SelectPreset(AnchorPreset preset, bool alignToParent)
    {
        var values = _view.Values;
        var parent = ParentSize();
        Write(alignToParent
            ? RectTransformMath.AlignToParent(values, preset.Min, preset.Max, parent)
            : RectTransformMath.WithAnchors(values, preset.Min, preset.Max, parent));
    }

    public void Dispose()
    {
        if (_context is not null)
        {
            _context.Scene.Changed -= OnSceneChanged;
        }
    }

    private VectorComponentViewModel Field(
        string label, string automationId, Func<RectTransformValues, float> read, Func<RectTransformValues, float, RectTransformValues> change)
    {
        return new VectorComponentViewModel(label, () => read(_view.Values), value =>
        {
            if (float.IsFinite(value))
            {
                Write(change(_view.Values, value));
            }
        }, automationId);
    }

    // X と Y の 2 つの欄で、ベクトルを 1 つ編集する行。上書きは、フィールドの全体で見る。
    private TransformVectorRowViewModel AxisRow(
        string label, string field, Func<RectTransformValues, Vector2> read, Func<RectTransformValues, Vector2, RectTransformValues> change)
    {
        var automationId = $"Inspector.{TypeName}.{field}";
        VectorComponentViewModel[] components =
        [
            Field("X", $"{automationId}.X", v => read(v).X, (v, x) => change(v, read(v) with { X = x })),
            Field("Y", $"{automationId}.Y", v => read(v).Y, (v, y) => change(v, read(v) with { Y = y })),
        ];
        string[] paths = [field];
        return new TransformVectorRowViewModel(
            label, field, automationId, components, () => IsOverridden(paths), apply => _context?.ChangePrefabOverride(TypeName, field, apply));
    }

    // 距離を 1 つ変えたときに直すのは、その軸だけ。もう一方の軸を計算し直すと、丸めで値が動く。
    private static RectTransformValues WithOffsetsX(RectTransformValues v, Func<RectOffsets, RectOffsets> change)
    {
        var next = RectTransformMath.WithOffsets(v, change(RectTransformMath.Offsets(v)));
        return v with
        {
            AnchoredPosition = v.AnchoredPosition with { X = next.AnchoredPosition.X },
            SizeDelta = v.SizeDelta with { X = next.SizeDelta.X },
        };
    }

    private static RectTransformValues WithOffsetsY(RectTransformValues v, Func<RectOffsets, RectOffsets> change)
    {
        var next = RectTransformMath.WithOffsets(v, change(RectTransformMath.Offsets(v)));
        return v with
        {
            AnchoredPosition = v.AnchoredPosition with { Y = next.AnchoredPosition.Y },
            SizeDelta = v.SizeDelta with { Y = next.SizeDelta.Y },
        };
    }

    private RectTransformValues WithPivot(RectTransformValues v, Vector2 pivot)
    {
        var rotation = Quaternion.Identity;
        var scale = Vector3.One;
        if (_context?.Scene.Find(_context.Entity)?.FindComponent(TransformView.TypeName) is { } transform)
        {
            var view = new TransformView(transform);
            rotation = view.LocalRotation;
            scale = view.LocalScale;
        }
        return RectTransformMath.WithPivot(v, Clamp01(pivot), ParentSize(), rotation, scale);
    }

    private static Vector2 Clamp01(Vector2 value)
    {
        return Vector2.Clamp(value, Vector2.Zero, Vector2.One);
    }

    // 親の大きさは覚えない。親やほかのエンティティの編集がすぐ効くように、編集のたびに求める。
    private Vector2 ParentSize()
    {
        return _context is null
            ? Vector2.Zero
            : UiParentSize.Compute(
                _context.Scene, _context.Entity, _context.UiScreenSize?.Invoke() ?? GameViewViewModel.DefaultUiScreenSize);
    }

    private bool IsRootCanvas()
    {
        return _context is not null && UiParentSize.IsRootCanvas(_context.Scene, _context.Entity);
    }

    // 変わったフィールドだけを、1 つのコマンドで書く。変化が無ければ、Undo に積まない。
    private void Write(RectTransformValues next)
    {
        if (IsRootCanvas())
        {
            return;
        }
        var current = _view.Values;
        var fields = new List<(string Path, JsonNode? Value)>();
        void Add(string field, Vector2 before, Vector2 after)
        {
            if (before != after)
            {
                fields.Add((field, JsonVectors.Write(after.X, after.Y)));
            }
        }
        if (!IsFinite(next.AnchorMin) || !IsFinite(next.AnchorMax) || !IsFinite(next.Pivot)
            || !IsFinite(next.AnchoredPosition) || !IsFinite(next.SizeDelta))
        {
            return;
        }
        Add(RectTransformView.AnchorMinField, current.AnchorMin, next.AnchorMin);
        Add(RectTransformView.AnchorMaxField, current.AnchorMax, next.AnchorMax);
        Add(RectTransformView.PivotField, current.Pivot, next.Pivot);
        Add(RectTransformView.AnchoredPositionField, current.AnchoredPosition, next.AnchoredPosition);
        Add(RectTransformView.SizeDeltaField, current.SizeDelta, next.SizeDelta);
        if (fields.Count == 0)
        {
            return;
        }
        if (_context is null)
        {
            foreach (var (field, value) in fields)
            {
                _data.Set(field, value);
            }
            NotifyAll();
            return;
        }
        _context.Undo.Execute(SetFieldsCommand.Create(_context.Scene, _context.Entity, TypeName, [.. fields]));
    }

    private void OnSceneChanged(object? sender, SceneChangedEventArgs e)
    {
        var context = _context!;
        // Undo と Redo でも、同じ通知で行の組と値が切り替わる。
        if (e.Changes.OfType<FieldsChanged>().Any(change => change.Id == context.Entity && change.TypeName == TypeName))
        {
            NotifyAll();
        }
        // 根の Canvas かは、祖先の Canvas で決まる。祖先かどうかは調べず、親子と Canvas の増減のたびに判定し直す。
        if (e.Changes.Any(change => change is EntityReparented
                or ComponentAdded { TypeName: CanvasType } or ComponentRemoved { TypeName: CanvasType }))
        {
            UpdateEnabled();
        }
    }

    private static bool IsFinite(Vector2 value)
    {
        return float.IsFinite(value.X) && float.IsFinite(value.Y);
    }

    // Prefab のインスタンスで、道筋のどれかが上書きか。
    private bool IsOverridden(IReadOnlyList<string> paths)
    {
        return _context is { } context && context.Scene.Find(context.Entity) is { } entity
            && paths.Any(path => PrefabOverrides.IsOverridden(entity, TypeName, path));
    }

    private void ShowAxisModes()
    {
        var values = _view.Values;
        Horizontal.ShowComponents(values.AnchorMin.X != values.AnchorMax.X ? _horizontalOffsets : _horizontalPosition);
        Vertical.ShowComponents(values.AnchorMin.Y != values.AnchorMax.Y ? _verticalOffsets : _verticalPosition);
    }

    private void UpdateEnabled()
    {
        var enabled = !IsRootCanvas();
        Preset.IsEnabled = enabled;
        foreach (var row in _vectorRows)
        {
            row.IsEnabled = enabled;
        }
    }

    private void NotifyAll()
    {
        ShowAxisModes();
        Preset.NotifyChanged();
        foreach (var row in _vectorRows)
        {
            row.NotifyChanged();
        }
    }
}

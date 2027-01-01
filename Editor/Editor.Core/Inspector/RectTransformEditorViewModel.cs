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
/// ただし、World Space の根の Canvas は、Width、Height、Pivot を編集できる。位置は Transform の Position で決める。
/// 再生中に選んだエンティティの値が届いていれば、その値を表示し、編集もその値から計算する（Transform の欄と同じ）。
/// このあいだは、見えている値と違う成分だけを書く。ほかの成分の再生中の値を、データに入れないため。
/// 親の大きさ、根の Canvas かどうか、並べる部品の判定も、実行中の木から求める。届いていなければ、データの値とシーンを使う。
/// 並べる部品（親の Layout Group、自分の Content Size Fitter）が決める値の欄は、編集できないようにして、ランタイムが決めた値を出す。
/// どの欄を止めるかは、シーンのデータから決める（切断中も止めるため）。値がまだ届いていなければ、保存した値を出す。
/// </remarks>
[CustomEditor(TypeName)]
public sealed class RectTransformEditorViewModel : ICustomComponentEditor
{
    public const string TypeName = RectTransformView.TypeName;

    private const string CanvasType = "Canvas";
    private static readonly string[] HorizontalPaths = ["anchoredPosition.x", "sizeDelta.x"];
    private static readonly string[] VerticalPaths = ["anchoredPosition.y", "sizeDelta.y"];
    private static readonly string[] WidthPaths = ["sizeDelta.x"];
    private static readonly string[] HeightPaths = ["sizeDelta.y"];

    private readonly ComponentData _data;
    private readonly RectTransformView _view;
    private readonly ComponentEditContext? _context;
    private readonly TransformVectorRowViewModel[] _vectorRows;

    // 行ごとに、伸ばさない軸の欄の組と、伸ばす軸の欄の組を持つ。行は作り直さず、出す組だけを替える。
    private readonly VectorComponentViewModel[] _horizontalPosition;
    private readonly VectorComponentViewModel[] _horizontalOffsets;
    private readonly VectorComponentViewModel[] _verticalPosition;
    private readonly VectorComponentViewModel[] _verticalOffsets;

    // World Space の根の Canvas で出す組。アンカーを配置に使わず、Size Delta がそのまま大きさになるので、大きさだけを出す。
    private readonly VectorComponentViewModel[] _horizontalSize;
    private readonly VectorComponentViewModel[] _verticalSize;

    private UiDrivenFields _driven = UiDrivenFields.None;
    private IReadOnlyList<string> _drivenSources = [];
    private bool _isWorldSpaceRoot;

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
        _horizontalSize = [_horizontalPosition[1]];
        _verticalSize = [_verticalPosition[1]];

        Preset = new AnchorPresetRowViewModel(
            () => AnchorPresets.Find(Shown().AnchorMin, Shown().AnchorMax)?.Name ?? "Custom", SelectPreset);
        Horizontal = new TransformVectorRowViewModel(
            "Horizontal", "Horizontal", $"{id}.Horizontal", _horizontalPosition,
            () => IsOverridden(HorizontalOverridePaths()), apply => _context?.ChangePrefabOverrides(TypeName, HorizontalOverridePaths(), apply));
        Vertical = new TransformVectorRowViewModel(
            "Vertical", "Vertical", $"{id}.Vertical", _verticalPosition,
            () => IsOverridden(VerticalOverridePaths()), apply => _context?.ChangePrefabOverrides(TypeName, VerticalOverridePaths(), apply));
        AnchorMin = AxisRow(
            "Anchor Min", RectTransformView.AnchorMinField, v => v.AnchorMin,
            (v, min) => RectTransformMath.WithAnchors(v, Vector2.Min(Clamp01(min), v.AnchorMax), v.AnchorMax, ParentSize()));
        AnchorMax = AxisRow(
            "Anchor Max", RectTransformView.AnchorMaxField, v => v.AnchorMax,
            (v, max) => RectTransformMath.WithAnchors(v, v.AnchorMin, Vector2.Max(Clamp01(max), v.AnchorMin), ParentSize()));
        Pivot = AxisRow("Pivot", RectTransformView.PivotField, v => v.Pivot, WithPivot);

        Driven = new UiDrivenRowViewModel($"{id}.Driven");
        _vectorRows = [Horizontal, Vertical, AnchorMin, AnchorMax, Pivot];
        Rows = [Preset, .. _vectorRows, Driven];
        UpdateDriven();
        _isWorldSpaceRoot = IsWorldSpaceRoot();
        ShowAxisModes();
        UpdateEnabled();
        if (_context is not null)
        {
            _context.Scene.Changed += OnSceneChanged;
            if (_context.UiDrivenRects is { } rects)
            {
                rects.Changed += OnDrivenRectChanged;
            }
            if (_context.PlayValues is { } playValues)
            {
                playValues.Changed += OnPlayValuesChanged;
            }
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

    /// <summary>値を決めている部品の名前の行。決めている部品が無ければ、隠れる。</summary>
    public UiDrivenRowViewModel Driven { get; }

    /// <summary>
    /// アンカーをプリセットの値にする。<paramref name="alignToParent"/> が偽なら見た目の四角を保ち、
    /// 真なら位置と大きさも親の端（伸ばす軸は親の大きさ）に合わせる。
    /// </summary>
    public void SelectPreset(AnchorPreset preset, bool alignToParent)
    {
        var values = Shown();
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
            if (_context.UiDrivenRects is { } rects)
            {
                rects.Changed -= OnDrivenRectChanged;
            }
            if (_context.PlayValues is { } playValues)
            {
                playValues.Changed -= OnPlayValuesChanged;
            }
        }
    }

    private VectorComponentViewModel Field(
        string label, string automationId, Func<RectTransformValues, float> read, Func<RectTransformValues, float, RectTransformValues> change)
    {
        return new VectorComponentViewModel(label, () => read(Shown()), value =>
        {
            if (float.IsFinite(value))
            {
                Write(change(Shown(), value));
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
        // World Space の根の位置は Transform が決める。四角を保つ分は、Write が Transform の位置に足す。
        if (IsWorldSpaceRoot())
        {
            return v with { Pivot = Clamp01(pivot) };
        }
        var rotation = Quaternion.Identity;
        var scale = Vector3.One;
        if (FindTransform() is { } transform)
        {
            var view = new TransformView(transform);
            rotation = view.LocalRotation;
            scale = view.LocalScale;
        }
        return RectTransformMath.WithPivot(v, Clamp01(pivot), ParentSize(), rotation, scale);
    }

    // 値が届いているあいだは、実行中の木。親の大きさ、根の Canvas かどうか、並べる部品を、ここから求める。
    private SceneDocument Tree(ComponentEditContext context)
    {
        return context.PlayValues?.FindScene(context.Entity) ?? context.Scene;
    }

    // 欄に出し、編集の計算の元にし、書くかどうかを比べる値。再生中の値が届いていれば、その値。
    private RectTransformValues Source()
    {
        return _context?.PlayValues?.FindComponent(_context.Entity, TypeName) is { } running ? new RectTransformView(running).Values : _view.Values;
    }

    private ComponentData? FindTransform()
    {
        return _context is not { } context
            ? null
            : context.PlayValues?.FindComponent(context.Entity, TransformView.TypeName)
                ?? context.Scene.Find(context.Entity)?.FindComponent(TransformView.TypeName);
    }

    private static Vector2 Clamp01(Vector2 value)
    {
        return Vector2.Clamp(value, Vector2.Zero, Vector2.One);
    }

    // 親の大きさは覚えない。親やほかのエンティティの編集がすぐ効くように、編集のたびに求める。
    // 祖先の大きさを部品が決めているときは、ランタイムから届いた大きさを使う。
    // 部品が決めた大きさは、シーンのデータからは分からないため。届くまでは、データから求める。
    private Vector2 ParentSize()
    {
        if (_context is null)
        {
            return Vector2.Zero;
        }
        var tree = Tree(_context);
        if (_context.UiDrivenRects is { } rects && UiDrivenValues.IsParentSizeDriven(tree, _context.Entity)
            && rects.TryGet(_context.Entity, out _, out _, out var parentSize))
        {
            return parentSize;
        }
        return UiParentSize.Compute(
            tree, _context.Entity, _context.UiScreenSize?.Invoke() ?? GameViewViewModel.DefaultUiScreenSize);
    }

    // 欄に出し、編集の計算の元にする値。元の値のうち、部品が決める値を、ランタイムが決めた値に替える。
    // 位置が決められる軸は、アンカーを親の左上にする（ランタイムの値は、親の左上から測ってあるため）。
    private RectTransformValues Shown()
    {
        var values = Source();
        if (_driven == UiDrivenFields.None)
        {
            return values;
        }
        var (min, max, position, size) = (values.AnchorMin, values.AnchorMax, values.AnchoredPosition, values.SizeDelta);
        // まだ届いていなければ、保存した値のまま出す。
        if (_context?.UiDrivenRects is not { } rects || !rects.TryGet(_context.Entity, out var runtimePosition, out var runtimeSize, out _))
        {
            (runtimePosition, runtimeSize) = (position, size);
        }
        if (_driven.HasFlag(UiDrivenFields.PositionX))
        {
            (min.X, max.X, position.X) = (0, 0, runtimePosition.X);
        }
        if (_driven.HasFlag(UiDrivenFields.PositionY))
        {
            (min.Y, max.Y, position.Y) = (1, 1, runtimePosition.Y);
        }
        if (_driven.HasFlag(UiDrivenFields.Width))
        {
            size.X = runtimeSize.X;
        }
        if (_driven.HasFlag(UiDrivenFields.Height))
        {
            size.Y = runtimeSize.Y;
        }
        return values with { AnchorMin = min, AnchorMax = max, AnchoredPosition = position, SizeDelta = size };
    }

    // 部品が決める値を、保存した値に戻す。画面の止め方だけに頼らず、ランタイムの値をデータに書かないため。
    private RectTransformValues KeepDriven(RectTransformValues next, RectTransformValues saved)
    {
        var (min, max, position, size) = (next.AnchorMin, next.AnchorMax, next.AnchoredPosition, next.SizeDelta);
        if (_driven.HasFlag(UiDrivenFields.PositionX))
        {
            (min.X, max.X, position.X) = (saved.AnchorMin.X, saved.AnchorMax.X, saved.AnchoredPosition.X);
        }
        if (_driven.HasFlag(UiDrivenFields.PositionY))
        {
            (min.Y, max.Y, position.Y) = (saved.AnchorMin.Y, saved.AnchorMax.Y, saved.AnchoredPosition.Y);
        }
        if (_driven.HasFlag(UiDrivenFields.Width))
        {
            size.X = saved.SizeDelta.X;
        }
        if (_driven.HasFlag(UiDrivenFields.Height))
        {
            size.Y = saved.SizeDelta.Y;
        }
        return next with { AnchorMin = min, AnchorMax = max, AnchoredPosition = position, SizeDelta = size };
    }

    // 決められる値を求め直す。結果が前と違えば真。
    private bool UpdateDriven()
    {
        if (_context is null)
        {
            return false;
        }
        var (fields, sources) = UiDrivenValues.Compute(Tree(_context), _context.Entity);
        if (fields == _driven && sources.SequenceEqual(_drivenSources))
        {
            return false;
        }
        (_driven, _drivenSources) = (fields, sources);
        Driven.Update(sources);
        return true;
    }

    // 届いた値は、止めた欄だけに知らせる。編集できる欄に知らせると、入力の途中の文字が消える。
    private void OnDrivenRectChanged(EntityId entity)
    {
        if (_driven == UiDrivenFields.None || entity != _context!.Entity)
        {
            return;
        }
        foreach (var component in Horizontal.Components.Concat(Vertical.Components).Where(component => !component.IsEnabled))
        {
            component.NotifyChanged();
        }
    }

    private bool IsRootCanvas()
    {
        return _context is not null && UiParentSize.IsRootCanvas(Tree(_context), _context.Entity);
    }

    private bool IsWorldSpaceRoot()
    {
        return _context is not null && UiParentSize.IsWorldSpaceRoot(Tree(_context), _context.Entity);
    }

    private string[] HorizontalOverridePaths()
    {
        return IsWorldSpaceRoot() ? WidthPaths : HorizontalPaths;
    }

    private string[] VerticalOverridePaths()
    {
        return IsWorldSpaceRoot() ? HeightPaths : VerticalPaths;
    }

    // World Space の根の Pivot を替えたときに、四角を保つために Transform の位置を動かすコマンド。動かさなくてよければ null。
    private SetFieldsCommand? MoveForPivot(ComponentEditContext context, RectTransformValues current, RectTransformValues next)
    {
        if (current.Pivot == next.Pivot || FindTransform() is not { } transform)
        {
            return null;
        }
        var view = new TransformView(transform);
        var position = view.LocalPosition
            + RectTransformMath.PivotMove((next.Pivot - current.Pivot) * current.SizeDelta, view.LocalRotation, view.LocalScale);
        if (!float.IsFinite(position.X) || !float.IsFinite(position.Y) || !float.IsFinite(position.Z))
        {
            return null;
        }
        var written = JsonVectors.Write(position.X, position.Y, position.Z);
        if (!context.ShowsPlayValues(TransformView.TypeName))
        {
            return SetFieldsCommand.Create(context.Scene, context.Entity, TransformView.TypeName, ("localPosition", written));
        }
        // 再生中の値を見せているあいだは、変わった成分だけを書く。
        var before = view.LocalPosition;
        float[] from = [before.X, before.Y, before.Z];
        float[] to = [position.X, position.Y, position.Z];
        var fields = Enumerable.Range(0, 3)
            .Where(axis => from[axis] != to[axis])
            .Select(axis => ($"localPosition.{axis}", written[axis]?.DeepClone()))
            .ToArray();
        return fields.Length == 0 ? null : SetFieldsCommand.Create(context.Scene, context.Entity, TransformView.TypeName, fields);
    }

    // 変わったフィールドだけを、1 つのコマンドで書く。変化が無ければ、Undo に積まない。
    private void Write(RectTransformValues next)
    {
        var isWorldSpaceRoot = IsWorldSpaceRoot();
        if (IsRootCanvas() && !isWorldSpaceRoot)
        {
            return;
        }
        // 書くかどうかは、見えている元の値と比べる。データの値とは比べない。
        var current = Source();
        next = KeepDriven(next, current);
        if (isWorldSpaceRoot)
        {
            // アンカーと位置は配置に使わないので、書かない。
            next = current with { Pivot = next.Pivot, SizeDelta = next.SizeDelta };
        }
        var fields = new List<(string Path, JsonNode? Value)>();
        // 再生中の値を見せているあいだは、変わった成分だけを書く。まとめて書くと、ほかの成分の再生中の値がデータに入る。
        var writesComponents = _context?.ShowsPlayValues(TypeName) == true;
        void Add(string field, Vector2 before, Vector2 after)
        {
            if (before == after)
            {
                return;
            }
            var written = JsonVectors.Write(after.X, after.Y);
            if (!writesComponents)
            {
                fields.Add((field, written));
                return;
            }
            if (before.X != after.X)
            {
                fields.Add(($"{field}.0", written[0]?.DeepClone()));
            }
            if (before.Y != after.Y)
            {
                fields.Add(($"{field}.1", written[1]?.DeepClone()));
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
        var command = SetFieldsCommand.Create(_context.Scene, _context.Entity, TypeName, [.. fields]);
        // Pivot と位置は、2 つのコンポーネントにまたがる。まとめて、Undo の 1 件にする。
        _context.Undo.Execute(isWorldSpaceRoot && MoveForPivot(_context, current, next) is { } move
            ? new CompositeCommand(command.Name, [command, move])
            : command);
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
                or ComponentAdded { TypeName: CanvasType } or ComponentRemoved { TypeName: CanvasType }
                || (change is FieldsChanged { TypeName: CanvasType } fields && fields.Id == context.Entity)))
        {
            // World Space かは、自分の Canvas の値で決まる。変わったときだけ値を知らせる（入力の途中の文字を消さないため）。
            var isWorldSpaceRoot = IsWorldSpaceRoot();
            UpdateEnabled();
            if (isWorldSpaceRoot != _isWorldSpaceRoot)
            {
                _isWorldSpaceRoot = isWorldSpaceRoot;
                NotifyAll();
            }
        }
        // 決められる値は、親の付け替え、親の部品の値と増減、アクティブの切り替え、祖先の Canvas の増減で変わる。
        // きっかけを並べると落とすので、変更の種類を見ずに求め直す。結果が同じなら知らせない（入力の途中の文字を消さないため）。
        if (UpdateDriven())
        {
            UpdateEnabled();
            NotifyAll();
        }
    }

    // どのコンポーネントの値が届いても呼ばれる。結果が同じなら知らせない（入力の途中の文字を消さないため）。
    // 祖先の値だけが変わっても、並べる部品と根の Canvas の判定が変わることがある。
    private void OnPlayValuesChanged()
    {
        var isDrivenChanged = UpdateDriven();
        var isWorldSpaceRoot = IsWorldSpaceRoot();
        UpdateEnabled();
        if (isDrivenChanged || isWorldSpaceRoot != _isWorldSpaceRoot)
        {
            _isWorldSpaceRoot = isWorldSpaceRoot;
            NotifyAll();
            return;
        }
        ShowAxisModes();
        var changed = false;
        foreach (var row in _vectorRows)
        {
            changed |= row.NotifyIfChanged();
        }
        if (changed)
        {
            Preset.NotifyChanged();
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
        if (IsWorldSpaceRoot())
        {
            Horizontal.ShowComponents(_horizontalSize);
            Vertical.ShowComponents(_verticalSize);
            return;
        }
        var values = Shown();
        Horizontal.ShowComponents(values.AnchorMin.X != values.AnchorMax.X ? _horizontalOffsets : _horizontalPosition);
        Vertical.ShowComponents(values.AnchorMin.Y != values.AnchorMax.Y ? _verticalOffsets : _verticalPosition);
    }

    private void UpdateEnabled()
    {
        var isWorldSpaceRoot = IsWorldSpaceRoot();
        var enabled = isWorldSpaceRoot || !IsRootCanvas();
        // 位置は、両方の軸がいつもいっしょに決まる。位置が決められると、アンカーも使われない。
        // World Space の根も、アンカーを使わない。
        var isPositionDriven = isWorldSpaceRoot || (_driven & (UiDrivenFields.PositionX | UiDrivenFields.PositionY)) != UiDrivenFields.None;
        Preset.IsEnabled = enabled && !isPositionDriven;
        foreach (var row in _vectorRows)
        {
            row.IsEnabled = enabled && (!isPositionDriven || (row != AnchorMin && row != AnchorMax));
        }
        var isWidthFree = !_driven.HasFlag(UiDrivenFields.Width);
        var isHeightFree = !_driven.HasFlag(UiDrivenFields.Height);
        _horizontalPosition[0].IsEnabled = !_driven.HasFlag(UiDrivenFields.PositionX);
        _horizontalPosition[1].IsEnabled = isWidthFree;
        _verticalPosition[0].IsEnabled = !_driven.HasFlag(UiDrivenFields.PositionY);
        _verticalPosition[1].IsEnabled = isHeightFree;
        // 端からの距離は、大きさと位置を分けて直せないので、大きさが決められると両方止める。
        foreach (var component in _horizontalOffsets)
        {
            component.IsEnabled = isWidthFree;
        }
        foreach (var component in _verticalOffsets)
        {
            component.IsEnabled = isHeightFree;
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

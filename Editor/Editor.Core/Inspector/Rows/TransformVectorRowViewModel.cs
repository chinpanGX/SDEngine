using System.Numerics;
using SDEngine.Editor.Core.Inspector.Fields;

namespace SDEngine.Editor.Core.Inspector.Rows;

/// <summary>
/// Transform の 1 行（Position、Rotation、Scale）。軸ラベル付きの 3 つの数値欄（X、Y、Z）を持つ。
/// 値の読み書きは <see cref="TransformEditorViewModel"/> が行う。
/// Rect Transform の行（軸ラベル付きの 2 つの数値欄）も、同じ形なのでこの型で出す。
/// </summary>
public sealed class TransformVectorRowViewModel : InspectorRowViewModel
{
    private static readonly string[] AxisLabels = ["X", "Y", "Z"];

    private readonly Func<bool> _isOverridden;
    private readonly Action<bool>? _changeOverride;
    private readonly IReadOnlyList<VectorComponentViewModel> _axes;
    private IReadOnlyList<VectorComponentViewModel> _components;
    private bool _isEnabled = true;

    /// <param name="firstAxis">出す最初の軸。2 なら Z だけを出す（X と Y を、別の行が出すとき）。</param>
    internal TransformVectorRowViewModel(
        string label, string fieldName, Func<Vector3> read, Action<int, float> commitAxis, Func<bool> isOverridden,
        Action<bool>? changeOverride = null, int firstAxis = 0)
    {
        _changeOverride = changeOverride;
        _isOverridden = isOverridden;
        Label = label;
        FieldName = fieldName;
        AutomationId = $"Inspector.{TransformEditorViewModel.TypeName}.{fieldName}";
        _axes =
        [
            .. Enumerable.Range(0, 3).Select(index => new VectorComponentViewModel(
                AxisLabels[index], () => Axis(read(), index), value => commitAxis(index, value), $"{AutomationId}.{AxisLabels[index]}")),
        ];
        _components = [.. _axes.Skip(firstAxis)];
    }

    /// <summary>欄を外で作って渡す形。欄の見出しと数が、行ごとに違うときに使う。</summary>
    internal TransformVectorRowViewModel(
        string label, string fieldName, string automationId, IReadOnlyList<VectorComponentViewModel> components,
        Func<bool> isOverridden, Action<bool>? changeOverride)
    {
        _changeOverride = changeOverride;
        _isOverridden = isOverridden;
        Label = label;
        FieldName = fieldName;
        AutomationId = automationId;
        _axes = components;
        _components = components;
    }

    public override string Label { get; }

    public override bool IsVisible => true;

    public override bool IsPrefabOverridden => _isOverridden();

    protected override void ChangeOverride(bool apply)
    {
        _changeOverride?.Invoke(apply);
    }

    /// <summary>型情報のフィールド名（<c>localPosition</c> など）。</summary>
    public string FieldName { get; }

    /// <summary>UI 自動化の ID（<c>Inspector.Transform.localPosition</c> など。軸の欄はこれに <c>.X</c> を足す）。</summary>
    public string AutomationId { get; }

    /// <summary>画面に出す欄。Transform の行は X、Y、Z（出さない軸は入らない）。</summary>
    public IReadOnlyList<VectorComponentViewModel> Components => _components;

    /// <summary>偽のとき、行の欄は編集できない。</summary>
    public bool IsEnabled
    {
        get => _isEnabled;
        internal set => SetProperty(ref _isEnabled, value);
    }

    public VectorComponentViewModel X => _axes[0];

    public VectorComponentViewModel Y => _axes[1];

    public VectorComponentViewModel Z => _axes[2];

    /// <summary>
    /// 出す欄を、別の組に替える。同じ組なら何もしない（入力の途中で、画面の欄を作り直さないため）。
    /// </summary>
    internal void ShowComponents(IReadOnlyList<VectorComponentViewModel> components)
    {
        if (ReferenceEquals(_components, components))
        {
            return;
        }
        _components = components;
        OnPropertyChanged(nameof(Components));
        // 成分の組が変わると、上書きを見る道筋も変わることがある。
        OnPropertyChanged(nameof(IsPrefabOverridden));
    }

    internal void NotifyChanged()
    {
        foreach (var component in Components)
        {
            component.NotifyChanged();
        }
        OnPropertyChanged(nameof(IsPrefabOverridden));
    }

    /// <summary>値が、最後に知らせた値と違う欄だけに知らせる。打ちかけの文字を、関係の無い値の変化で消さないため。</summary>
    internal bool NotifyIfChanged()
    {
        var changed = false;
        foreach (var component in Components)
        {
            changed |= component.NotifyIfChanged();
        }
        if (changed)
        {
            OnPropertyChanged(nameof(IsPrefabOverridden));
        }
        return changed;
    }

    private static float Axis(Vector3 value, int index)
    {
        return index switch
        {
            0 => value.X,
            1 => value.Y,
            _ => value.Z,
        };
    }
}

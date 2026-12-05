using System.Numerics;
using SDEngine.Editor.Core.Inspector.Fields;

namespace SDEngine.Editor.Core.Inspector.Rows;

/// <summary>
/// Transform の 1 行（Position、Rotation、Scale）。軸ラベル付きの 3 つの数値欄（X、Y、Z）を持つ。
/// 値の読み書きは <see cref="TransformEditorViewModel"/> が行う。
/// </summary>
public sealed class TransformVectorRowViewModel : InspectorRowViewModel
{
    private static readonly string[] AxisLabels = ["X", "Y", "Z"];

    private readonly Func<bool> _isOverridden;
    private readonly Action<bool>? _changeOverride;

    internal TransformVectorRowViewModel(
        string label, string fieldName, Func<Vector3> read, Action<int, float> commitAxis, Func<bool> isOverridden,
        Action<bool>? changeOverride = null)
    {
        _changeOverride = changeOverride;
        _isOverridden = isOverridden;
        Label = label;
        FieldName = fieldName;
        AutomationId = $"Inspector.{TransformEditorViewModel.TypeName}.{fieldName}";
        Components =
        [
            .. Enumerable.Range(0, 3).Select(index => new VectorComponentViewModel(
                AxisLabels[index], () => Axis(read(), index), value => commitAxis(index, value), $"{AutomationId}.{AxisLabels[index]}")),
        ];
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

    /// <summary>X、Y、Z の欄。</summary>
    public IReadOnlyList<VectorComponentViewModel> Components { get; }

    public VectorComponentViewModel X => Components[0];

    public VectorComponentViewModel Y => Components[1];

    public VectorComponentViewModel Z => Components[2];

    internal void NotifyChanged()
    {
        foreach (var component in Components)
        {
            component.NotifyChanged();
        }
        OnPropertyChanged(nameof(IsPrefabOverridden));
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

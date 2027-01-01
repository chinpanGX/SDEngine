using System.ComponentModel;
using SDEngine.Editor.Core.Inspector.Rows;
using SDEngine.Editor.Core.Registration;

namespace SDEngine.Editor.Core.Inspector.Fields;

/// <summary>
/// Vector2 〜 4（<c>vec2</c>、<c>vec3</c>、<c>vec4</c>）。要素は X、Y、Z、W。<c>min</c>、<c>max</c> は全要素に掛ける。
/// 値は JSON の配列（要素の数は型の名前の数）。
/// </summary>
[PropertyDrawer("vec2")]
[PropertyDrawer("vec3")]
[PropertyDrawer("vec4")]
public sealed class VectorFieldViewModel : FieldRowViewModel
{
    private static readonly string[] AxisLabels = ["X", "Y", "Z", "W"];

    public VectorFieldViewModel(FieldViewModel field) : base(field)
    {
        ComponentCount = field.Schema.FieldType switch
        {
            "vec2" => 2,
            "vec3" => 3,
            _ => 4,
        };
        ComponentLabels = [.. AxisLabels.Take(ComponentCount)];
        Components =
        [
            .. Enumerable.Range(0, ComponentCount)
                .Select(index => new VectorComponentViewModel(
                    AxisLabels[index], () => Value[index], value => CommitComponent(index, value), $"{AutomationId}.{AxisLabels[index]}")),
        ];
        PropertyChanged += OnSelfPropertyChanged;
    }

    public int ComponentCount { get; }

    public IReadOnlyList<string> ComponentLabels { get; }

    /// <summary>要素ごとの欄。</summary>
    public IReadOnlyList<VectorComponentViewModel> Components { get; }

    public IReadOnlyList<float> Value => JsonValues.GetFloats(Field.Value, new float[ComponentCount]);

    /// <summary><c>min</c>、<c>max</c> に丸めて確定する（Undo 1 回）。</summary>
    /// <exception cref="ArgumentException">要素の数が違うとき。</exception>
    public void Commit(IReadOnlyList<float> value)
    {
        if (value.Count != ComponentCount)
        {
            throw new ArgumentException($"{Name} の要素は {ComponentCount} 個: {value.Count}", nameof(value));
        }
        var clamped = new float[ComponentCount];
        for (var index = 0; index < ComponentCount; ++index)
        {
            clamped[index] = float.IsFinite(value[index]) ? Clamp(value[index]) : Value[index];
        }
        if (Field.Owner.WritesComponents(Field, ComponentCount))
        {
            Field.Owner.CommitFieldComponents(Field, Value, clamped);
        }
        else if (!clamped.SequenceEqual(Value))
        {
            CommitValue(JsonValues.ToArray(clamped));
        }
    }

    /// <exception cref="ArgumentOutOfRangeException">要素の番号が範囲の外のとき。</exception>
    public void CommitComponent(int index, float value)
    {
        ArgumentOutOfRangeException.ThrowIfNegative(index);
        ArgumentOutOfRangeException.ThrowIfGreaterThanOrEqual(index, ComponentCount);
        var next = Value.ToArray();
        if (Field.Owner.WritesComponents(Field, ComponentCount))
        {
            // 変えた成分だけを丸める。ほかの成分は、範囲の外の再生中の値でも書かない。
            if (float.IsFinite(value))
            {
                var shown = next.ToArray();
                next[index] = Clamp(value);
                Field.Owner.CommitFieldComponents(Field, shown, next);
            }
            return;
        }
        next[index] = value;
        Commit(next);
    }

    private float Clamp(float value)
    {
        var meta = Field.Schema.Meta;
        if (meta.Min is { } min)
        {
            value = MathF.Max(min, value);
        }
        if (meta.Max is { } max)
        {
            value = MathF.Min(max, value);
        }
        return value;
    }

    private void OnSelfPropertyChanged(object? sender, PropertyChangedEventArgs e)
    {
        if (e.PropertyName == nameof(FieldViewModel.Value))
        {
            foreach (var component in Components)
            {
                component.NotifyChanged();
            }
        }
    }
}

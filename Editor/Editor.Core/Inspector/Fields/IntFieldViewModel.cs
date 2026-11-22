using System.Text.Json.Nodes;
using SDEngine.Editor.Core.Inspector.Rows;
using SDEngine.Editor.Core.Registration;
using SDEngine.Editor.Core.Schema;

namespace SDEngine.Editor.Core.Inspector.Fields;

/// <summary>int のフィールド。<c>min</c>、<c>max</c>、<c>range</c>、<c>step</c>、<c>unit</c> の扱いは <see cref="FloatFieldViewModel"/> と同じ（<c>step</c> は整数に丸める）。</summary>
[PropertyDrawer("int")]
public sealed class IntFieldViewModel : FieldRowViewModel
{
    private FieldDragSession? _drag;

    public IntFieldViewModel(FieldViewModel field) : base(field)
    {
    }

    private FieldMetaSchema Meta => Field.Schema.Meta;

    public int Value
    {
        get => JsonValues.GetInt(Field.Value);
        set => Commit(value);
    }

    public bool IsSlider => Meta.Range is not null;

    public int? Minimum => Meta.Range is { } range ? (int)MathF.Ceiling(range.Min) : Meta.Min is { } min ? (int)MathF.Ceiling(min) : null;

    public int? Maximum => Meta.Range is { } range ? (int)MathF.Floor(range.Max) : Meta.Max is { } max ? (int)MathF.Floor(max) : null;

    public int? Step => Meta.Step is { } step ? Math.Max(1, (int)MathF.Round(step)) : null;

    public string Unit => Meta.Unit;

    public bool HasUnit => Unit.Length > 0;

    public int Clamp(int value)
    {
        if (Minimum is { } minimum)
        {
            value = Math.Max(minimum, value);
        }
        if (Maximum is { } maximum)
        {
            value = Math.Min(maximum, value);
        }
        return value;
    }

    public void Commit(int value)
    {
        CommitValue(JsonValue.Create(Clamp(value)));
    }

    /// <exception cref="InvalidOperationException">すでにドラッグ中のとき。</exception>
    public void BeginDrag()
    {
        if (_drag is not null)
        {
            throw new InvalidOperationException("すでにドラッグ中");
        }
        _drag = BeginDragSession();
    }

    public void Drag(int value)
    {
        if (_drag is null)
        {
            Commit(value);
        }
        else
        {
            _drag.Update(JsonValue.Create(Clamp(value)));
        }
    }

    public void EndDrag(bool commit)
    {
        var drag = _drag;
        _drag = null;
        if (drag is null)
        {
            return;
        }
        if (commit)
        {
            drag.Commit();
        }
        else
        {
            drag.Cancel();
        }
    }
}

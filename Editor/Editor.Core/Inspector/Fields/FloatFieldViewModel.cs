using System.Text.Json.Nodes;
using SDEngine.Editor.Core.Inspector.Rows;
using SDEngine.Editor.Core.Registration;
using SDEngine.Editor.Core.Schema;

namespace SDEngine.Editor.Core.Inspector.Fields;

/// <summary>
/// float のフィールド。<c>min</c>、<c>max</c> に丸める（丸めはエディタが行う）。<c>range</c> があればスライダー（<see cref="IsSlider"/>）で、
/// 範囲は <c>range</c> を優先する。<c>step</c> はドラッグと矢印の刻み、<c>unit</c> は値の右に出す。
/// スライダーのドラッグは、途中の値を反映し、離したときに Undo 1 回（<see cref="BeginDrag"/>、<see cref="Drag"/>、<see cref="EndDrag"/>。D-EDT-10）。
/// </summary>
[PropertyDrawer("float")]
public sealed class FloatFieldViewModel : FieldRowViewModel
{
    private FieldDragSession? _drag;
    private string? _unitOverride;

    public FloatFieldViewModel(FieldViewModel field) : base(field)
    {
    }

    private FieldMetaSchema Meta => Field.Schema.Meta;

    public float Value
    {
        get => JsonValues.GetFloat(Field.Value);
        set => Commit(value);
    }

    public bool IsSlider => Meta.Range is not null;

    /// <summary>範囲の下限。<c>range</c>、なければ <c>min</c>。無ければ null。</summary>
    public float? Minimum => Meta.Range?.Min ?? Meta.Min;

    /// <summary>範囲の上限。<c>range</c>、なければ <c>max</c>。無ければ null。</summary>
    public float? Maximum => Meta.Range?.Max ?? Meta.Max;

    public float? Step => Meta.Step;

    /// <summary>値の右に出す単位。<see cref="SetUnit"/> で替えていなければ、型情報の <c>unit</c>。</summary>
    public string Unit => _unitOverride ?? Meta.Unit;

    public bool HasUnit => Unit.Length > 0;

    /// <summary>
    /// 単位を、ほかのフィールドの値で変わる単位（Light の Type ごとの Intensity など。<see cref="LightIntensityUnits"/>）に替える。
    /// null で型情報の <c>unit</c> に戻す。
    /// </summary>
    internal void SetUnit(string? unit)
    {
        if (_unitOverride == unit)
        {
            return;
        }
        _unitOverride = unit;
        OnPropertyChanged(nameof(Unit));
        OnPropertyChanged(nameof(HasUnit));
    }

    /// <summary>min、max（または range）に丸めた値。</summary>
    public float Clamp(float value)
    {
        if (Minimum is { } minimum)
        {
            value = MathF.Max(minimum, value);
        }
        if (Maximum is { } maximum)
        {
            value = MathF.Min(maximum, value);
        }
        return value;
    }

    /// <summary>丸めて確定する（Undo 1 回）。数でない値（NaN、無限大）は無視する。</summary>
    public void Commit(float value)
    {
        if (float.IsFinite(value))
        {
            CommitValue(JsonValue.Create(Clamp(value)));
        }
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

    /// <summary>ドラッグ中の値。丸めてデータに反映する（Undo には積まない）。ドラッグ中でなければ <see cref="Commit"/> と同じ。</summary>
    public void Drag(float value)
    {
        if (_drag is null)
        {
            Commit(value);
        }
        else if (float.IsFinite(value))
        {
            _drag.Update(JsonValue.Create(Clamp(value)));
        }
    }

    /// <summary>ドラッグを終える。<paramref name="commit"/> が真なら Undo 1 回にまとめ、偽なら開始の値に戻す。</summary>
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

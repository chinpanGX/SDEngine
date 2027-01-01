using System.ComponentModel;
using SDEngine.Editor.Core.Inspector.Rows;
using SDEngine.Editor.Core.Registration;

namespace SDEngine.Editor.Core.Inspector.Fields;

/// <summary>
/// 色のフィールド（R、G、B、A の配列）。<c>hdr</c> でなければ 0〜1 に丸め、<c>hdr</c> なら 0 以上で上限なし。
/// アルファの欄は <c>showAlpha</c> のときだけ出す（値は 4 要素のまま持つ）。
/// </summary>
[PropertyDrawer("color")]
public sealed class ColorFieldViewModel : FieldRowViewModel
{
    private static readonly string[] ChannelLabels = ["R", "G", "B", "A"];
    private static readonly float[] Opaque = [0, 0, 0, 1];

    public ColorFieldViewModel(FieldViewModel field) : base(field)
    {
        Components =
        [
            .. Enumerable.Range(0, field.Schema.Meta.ShowAlpha ? 4 : 3)
                .Select(index => new VectorComponentViewModel(
                    ChannelLabels[index], () => Value[index], value => CommitChannel(index, value), $"{AutomationId}.{ChannelLabels[index]}")),
        ];
        PropertyChanged += OnSelfPropertyChanged;
    }

    public bool IsHdr => Field.Schema.Meta.Hdr;

    public bool ShowAlpha => Field.Schema.Meta.ShowAlpha;

    /// <summary>R、G、B と、<see cref="ShowAlpha"/> のとき A の欄（<see cref="Value"/> は 4 要素のまま）。</summary>
    public IReadOnlyList<VectorComponentViewModel> Components { get; }

    public IReadOnlyList<float> Value => JsonValues.GetFloats(Field.Value, Opaque);

    /// <summary>見本の色（#RRGGBB。0〜1 に丸め、ガンマの変換はしない）。</summary>
    public string Hex
    {
        get
        {
            var value = Value;
            static int Byte(float channel) => (int)MathF.Round(Math.Clamp(channel, 0f, 1f) * 255f);
            return $"#{Byte(value[0]):X2}{Byte(value[1]):X2}{Byte(value[2]):X2}";
        }
    }

    /// <summary>丸めて確定する（Undo 1 回）。</summary>
    /// <exception cref="ArgumentException">要素が 4 個でないとき。</exception>
    public void Commit(IReadOnlyList<float> value)
    {
        if (value.Count != 4)
        {
            throw new ArgumentException($"{Name} の色は 4 要素（RGBA）: {value.Count}", nameof(value));
        }
        var clamped = new float[4];
        for (var index = 0; index < 4; ++index)
        {
            clamped[index] = float.IsFinite(value[index]) ? ClampChannel(index, value[index]) : Value[index];
        }
        if (Field.Owner.WritesComponents(Field, 4))
        {
            Field.Owner.CommitFieldComponents(Field, Value, clamped);
        }
        else if (!clamped.SequenceEqual(Value))
        {
            CommitValue(JsonValues.ToArray(clamped));
        }
    }

    private void CommitChannel(int index, float value)
    {
        var next = Value.ToArray();
        if (Field.Owner.WritesComponents(Field, 4))
        {
            // 変えた成分だけを丸める。ほかの成分は、範囲の外の再生中の値でも書かない。
            if (float.IsFinite(value))
            {
                var shown = next.ToArray();
                next[index] = ClampChannel(index, value);
                Field.Owner.CommitFieldComponents(Field, shown, next);
            }
            return;
        }
        next[index] = value;
        Commit(next);
    }

    // アルファは HDR でも 0〜1。
    private float ClampChannel(int index, float value)
    {
        return IsHdr && index < 3 ? MathF.Max(0f, value) : Math.Clamp(value, 0f, 1f);
    }

    private void OnSelfPropertyChanged(object? sender, PropertyChangedEventArgs e)
    {
        if (e.PropertyName == nameof(FieldViewModel.Value))
        {
            foreach (var component in Components)
            {
                component.NotifyChanged();
            }
            OnPropertyChanged(nameof(Hex));
        }
    }
}

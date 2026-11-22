using CommunityToolkit.Mvvm.ComponentModel;

namespace SDEngine.Editor.Core.Inspector.Fields;

/// <summary>ベクトルか色の、要素 1 つ（X、Y、Z、W / R、G、B、A）の欄。値を書くと、親の行が丸めて確定する。</summary>
public sealed class VectorComponentViewModel : ObservableObject
{
    private readonly Func<float> _read;
    private readonly Action<float> _write;

    internal VectorComponentViewModel(string label, Func<float> read, Action<float> write)
    {
        Label = label;
        _read = read;
        _write = write;
    }

    public string Label { get; }

    public float Value
    {
        get => _read();
        set => _write(value);
    }

    internal void NotifyChanged()
    {
        OnPropertyChanged(nameof(Value));
    }
}

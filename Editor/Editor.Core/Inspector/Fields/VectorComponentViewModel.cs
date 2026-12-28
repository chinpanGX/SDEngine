using CommunityToolkit.Mvvm.ComponentModel;

namespace SDEngine.Editor.Core.Inspector.Fields;

/// <summary>ベクトルか色の、要素 1 つ（X、Y、Z、W / R、G、B、A）の欄。値を書くと、親の行が丸めて確定する。</summary>
public sealed class VectorComponentViewModel : ObservableObject
{
    private readonly Func<float> _read;
    private readonly Action<float> _write;
    private bool _isEnabled = true;

    internal VectorComponentViewModel(string label, Func<float> read, Action<float> write, string automationId = "")
    {
        Label = label;
        AutomationId = automationId;
        _read = read;
        _write = write;
    }

    public string Label { get; }

    /// <summary>UI 自動化の ID（<c>Inspector.&lt;コンポーネントの型名&gt;.&lt;フィールド名&gt;.&lt;軸&gt;</c>）。</summary>
    public string AutomationId { get; }

    public float Value
    {
        get => _read();
        set => _write(value);
    }

    /// <summary>偽のとき、この欄だけ編集できない（行のほかの欄は編集できる）。</summary>
    public bool IsEnabled
    {
        get => _isEnabled;
        internal set => SetProperty(ref _isEnabled, value);
    }

    /// <summary>値を確定する。<see cref="Value"/> に書くのと同じ（親の行が丸めて、Undo 1 回にする）。</summary>
    public void Commit(float value)
    {
        _write(value);
    }

    internal void NotifyChanged()
    {
        OnPropertyChanged(nameof(Value));
    }
}

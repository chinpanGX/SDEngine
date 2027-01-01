using CommunityToolkit.Mvvm.ComponentModel;

namespace SDEngine.Editor.Core.Inspector.Fields;

/// <summary>ベクトルか色の、要素 1 つ（X、Y、Z、W / R、G、B、A）の欄。値を書くと、親の行が丸めて確定する。</summary>
public sealed class VectorComponentViewModel : ObservableObject
{
    private readonly Func<float> _read;
    private readonly Action<float> _write;
    private bool _isEnabled = true;
    private bool _isTyping;
    private float _notified;

    internal VectorComponentViewModel(string label, Func<float> read, Action<float> write, string automationId = "")
    {
        Label = label;
        AutomationId = automationId;
        _read = read;
        _write = write;
        _notified = read();
    }

    public string Label { get; }

    /// <summary>UI 自動化の ID（<c>Inspector.&lt;コンポーネントの型名&gt;.&lt;フィールド名&gt;.&lt;軸&gt;</c>）。</summary>
    public string AutomationId { get; }

    public float Value
    {
        get => _read();
        set => Commit(value);
    }

    /// <summary>
    /// 利用者が文字を打っている途中のとき真。真のあいだは、<see cref="Value"/> の変更を知らせない（届いた値で、打ちかけの文字を消さないため）。
    /// 偽に戻すと、今の値を知らせる。
    /// </summary>
    public bool IsTyping
    {
        get => _isTyping;
        set
        {
            if (_isTyping == value)
            {
                return;
            }
            _isTyping = value;
            if (!value)
            {
                NotifyChanged();
            }
        }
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
        // 書いたら、打っている途中ではない。同じ値で書かれなかったときも、欄を今の値に戻す。
        IsTyping = false;
    }

    internal void NotifyChanged()
    {
        if (_isTyping)
        {
            return;
        }
        _notified = _read();
        OnPropertyChanged(nameof(Value));
    }

    /// <summary>見えている値が、最後に知らせた値と違うときだけ知らせる。知らせたら真。</summary>
    internal bool NotifyIfChanged()
    {
        // NaN は自分と等しくないので、Equals で比べる。
        if (_isTyping || _read().Equals(_notified))
        {
            return false;
        }
        NotifyChanged();
        return true;
    }
}

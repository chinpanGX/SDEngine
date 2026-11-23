using SDEngine.Editor.Core.Protocol;

namespace SDEngine.Editor.Core.Selection;

/// <summary>
/// 選択の変更を <c>SetSelection</c> としてランタイムへ送る（制御のコマンド。最新が勝つ。FR-EDT-10、21 3.4 節）。
/// つながっていないあいだは送らず、つないだとき（つなぎ直しも）は今の選択を送り直す。選択は digest に含めない。UI スレッドで使う。
/// </summary>
public sealed class SelectionSync : IDisposable
{
    private readonly SelectionService _selection;
    private readonly IRuntimeChannel _channel;

    public SelectionSync(SelectionService selection, IRuntimeChannel channel)
    {
        _selection = selection;
        _channel = channel;
        _selection.Changed += OnChanged;
        _channel.Connected += Send;
    }

    public void Dispose()
    {
        _selection.Changed -= OnChanged;
        _channel.Connected -= Send;
    }

    private void OnChanged(object? sender, EventArgs e)
    {
        Send();
    }

    private void Send()
    {
        if (!_channel.IsConnected)
        {
            return;
        }
        var body = new SetSelection
        {
            Ids = _selection.Selected.Select(id => id.ToString()).ToList(),
            Primary = _selection.Primary?.ToString() ?? "",
        };
        _channel.Send(Envelope.Create(EnvelopeKind.Command, SetSelection.MessageType, body));
    }
}
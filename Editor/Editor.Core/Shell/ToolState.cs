using CommunityToolkit.Mvvm.ComponentModel;
using SDEngine.Editor.Core.Protocol;

namespace SDEngine.Editor.Core.Shell;

public enum TransformTool
{
    Hand,
    Move,
    Rotate,
    Scale,
}

public enum PivotMode
{
    Pivot,
    Center,
}

public enum ToolSpace
{
    Global,
    Local,
}

/// <summary>
/// 今のツール（Hand / Move / Rotate / Scale）、Pivot / Center、Global / Local。
/// 変わったら <c>SetTool</c>（制御のコマンド。最新が勝つので seq は付けない）をランタイムへ送る。
/// 止まっているあいだは送らず、つないだら今の値を送り直す。ショートカット（FR-EDT-07）とギズモ（FR-SV-05）も同じものを使う。
/// </summary>
public sealed class ToolState : ObservableObject
{
    private readonly IRuntimeChannel _channel;
    private TransformTool _current = TransformTool.Move;
    private PivotMode _pivot = PivotMode.Pivot;
    private ToolSpace _space = ToolSpace.Global;

    public ToolState(IRuntimeChannel channel)
    {
        _channel = channel;
        _channel.Connected += SendCurrent;
    }

    public TransformTool Current => _current;

    public PivotMode Pivot => _pivot;

    public ToolSpace Space => _space;

    public void SelectTool(TransformTool tool)
    {
        if (SetProperty(ref _current, tool, nameof(Current)))
        {
            SendCurrent();
        }
    }

    public void SelectPivot(PivotMode pivot)
    {
        if (SetProperty(ref _pivot, pivot, nameof(Pivot)))
        {
            SendCurrent();
        }
    }

    public void SelectSpace(ToolSpace space)
    {
        if (SetProperty(ref _space, space, nameof(Space)))
        {
            SendCurrent();
        }
    }

    private void SendCurrent()
    {
        if (!_channel.IsConnected)
        {
            return;
        }
        var message = new SetTool
        {
            Tool = Enum.Parse<GizmoTool>(_current.ToString()),
            Pivot = Enum.Parse<GizmoPivot>(_pivot.ToString()),
            Space = Enum.Parse<GizmoSpace>(_space.ToString()),
        };
        _channel.Send(Envelope.Create(EnvelopeKind.Command, SetTool.MessageType, message));
    }
}

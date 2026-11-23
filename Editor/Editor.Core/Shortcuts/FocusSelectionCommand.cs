using System.Windows.Input;
using SDEngine.Editor.Core.Protocol;
using SDEngine.Editor.Core.SceneView;
using SDEngine.Editor.Core.Selection;

namespace SDEngine.Editor.Core.Shortcuts;

/// <summary>
/// F。今の選択があれば、ランタイムに <c>FocusSelection</c> を送って、選択物の AABB の中心へ注視点を動かさせる（D-EDT-17 の (3)）。
/// 選択が無ければ何も送らない。Scene View と Hierarchy のどちらにフォーカスがあるときも、同じコマンドを使う。
/// </summary>
public sealed class FocusSelectionCommand : ICommand
{
    private readonly SelectionService _selection;
    private readonly IRuntimeChannel _channel;

    public FocusSelectionCommand(SelectionService selection, IRuntimeChannel channel)
    {
        ArgumentNullException.ThrowIfNull(selection);
        ArgumentNullException.ThrowIfNull(channel);
        _selection = selection;
        _channel = channel;
        _selection.Changed += (_, _) => CanExecuteChanged?.Invoke(this, EventArgs.Empty);
    }

    public event EventHandler? CanExecuteChanged;

    public bool CanExecute(object? parameter)
    {
        return _selection.Selected.Count > 0;
    }

    public void Execute(object? parameter)
    {
        if (CanExecute(parameter))
        {
            _channel.Send(Envelope.Create(EnvelopeKind.Command, FocusSelection.MessageType, new FocusSelection { ViewId = SceneViewViewModel.SceneViewId }));
        }
    }
}

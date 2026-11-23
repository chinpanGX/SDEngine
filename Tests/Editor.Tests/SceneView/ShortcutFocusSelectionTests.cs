using SDEngine.Editor.Core.Data;
using SDEngine.Editor.Core.Protocol;
using SDEngine.Editor.Core.SceneView;
using SDEngine.Editor.Core.Selection;
using SDEngine.Editor.Core.Shortcuts;
using SDEngine.Editor.Core.Sync;
using SDEngine.Editor.Core.Undo;
using SDEngine.Editor.Tests.Fakes;
using SDEngine.Editor.Tests.Shortcuts;
using Xunit;

namespace SDEngine.Editor.Tests.SceneView;

// FR-SV-03 の受け入れ条件 3 のエディタ側（D-EDT-17 の (3)）: ランタイムが返した Shortcut{F} を受けて、選択があれば FocusSelection を送る。
// FR-EDT-07 で、F の送信を FocusSelectionCommand と ShortcutMap に載せ替えた（11 個のキーの判定は ShortcutDispatcherTests）。
public sealed class ShortcutFocusSelectionTests
{
    private sealed class NoCommit : IPendingInputCommitter
    {
        public void Commit()
        {
        }
    }

    private static (FakeRuntimeChannel Channel, SelectionService Selection, List<string> Warnings) Build()
    {
        var channel = new FakeRuntimeChannel(connected: true);
        var selection = new SelectionService();
        var warnings = new List<string>();
        var router = new RuntimeEventRouter(channel);
        new ShortcutDispatcher(new ShortcutFixture(new FocusSelectionCommand(selection, channel)).Map, warnings.Add).Attach(router);
        return (channel, selection, warnings);
    }

    private static Envelope ShortcutEvent(string chord) =>
        Envelope.Create(EnvelopeKind.Event, Shortcut.MessageType, new Shortcut { Chord = chord });

    [Fact]
    public void FWithASelectionSendsFocusSelection()
    {
        var (channel, selection, warnings) = Build();
        var entity = new EntityId(Guid.NewGuid());
        selection.Set([entity], entity);

        channel.RaiseMessage(ShortcutEvent("F"));

        var sent = Assert.Single(channel.Sent<FocusSelection>());
        Assert.Equal(SceneViewViewModel.SceneViewId, sent.ViewId);
        Assert.Empty(warnings);
    }

    [Fact]
    public void FWithoutASelectionSendsNothingAndIsNotAnUnknownShortcut()
    {
        var (channel, _, warnings) = Build();

        channel.RaiseMessage(ShortcutEvent("F"));

        Assert.Empty(channel.Sent<FocusSelection>());
        Assert.Empty(warnings);
    }

    [Fact]
    public void CtrlZStillUndoesAndOtherChordsAreStillUnknown()
    {
        var (channel, selection, warnings) = Build();
        var entity = new EntityId(Guid.NewGuid());
        selection.Set([entity], entity);

        channel.RaiseMessage(ShortcutEvent("Ctrl+Z"));
        channel.RaiseMessage(ShortcutEvent("G"));

        Assert.Empty(channel.Sent<FocusSelection>());
        Assert.Single(warnings);
    }
}

using SDEngine.Editor.Core.Protocol;
using SDEngine.Editor.Core.SceneView;
using SDEngine.Editor.Core.Selection;
using SDEngine.Editor.Core.Shortcuts;
using SDEngine.Editor.Core.Sync;
using SDEngine.Editor.Core.Undo;
using SDEngine.Editor.Tests.Shortcuts;
using SDEngine.Editor.Tests.Fakes;
using Xunit;

namespace SDEngine.Editor.Tests.SceneView;

// FR-SV-01 の受け入れ条件 4 の (2) の順序（U-13）: ViewFocus を受けたら入力を確定し、そのあとに届いた Shortcut を処理する。
public sealed class FocusOrderTests
{
    private sealed class LoggingCommand(List<string> log) : IUndoableCommand
    {
        public string Name => "edit";

        public void Do() => log.Add("do");

        public void Undo() => log.Add("shortcut");
    }

    private sealed class NoCommit : IPendingInputCommitter
    {
        public void Commit()
        {
        }
    }

    private static (FakeRuntimeChannel Channel, UndoStack Stack) Build(List<string> log, FakeEditorFocus focus, Action<string>? warn = null)
    {
        var channel = new FakeRuntimeChannel(connected: true);
        var router = new RuntimeEventRouter(channel);
        var view = new SceneViewViewModel(new SelectionService(), channel);
        view.Attach(router, focus);
        var stack = new UndoStack();
        stack.Execute(new LoggingCommand(log));
        log.Clear();
        new ShortcutDispatcher(new ShortcutFixture(undo: new UndoCommands(stack, new NoCommit()).UndoCommand).Map, warn ?? (_ => { })).Attach(router);
        return (channel, stack);
    }

    [Fact]
    public void ViewFocusCommitsTheTextBeforeTheShortcutRuns()
    {
        var log = new List<string>();
        var focus = new FakeEditorFocus(() => log.Add("commit"));
        var (channel, _) = Build(log, focus);

        channel.RaiseMessage(Envelope.Create(EnvelopeKind.Event, ViewFocus.MessageType, new ViewFocus { Focused = true }));
        channel.RaiseMessage(Envelope.Create(EnvelopeKind.Event, Shortcut.MessageType, new Shortcut { Chord = "Ctrl+Z" }));

        Assert.Equal(["commit", "shortcut"], log);
    }

    [Fact]
    public void LosingFocusDoesNotReleaseTheEditorFocus()
    {
        var log = new List<string>();
        var focus = new FakeEditorFocus(() => log.Add("commit"));
        var (channel, _) = Build(log, focus);

        channel.RaiseMessage(Envelope.Create(EnvelopeKind.Event, ViewFocus.MessageType, new ViewFocus { Focused = false }));

        Assert.Equal(0, focus.ReleaseCount);
    }

    [Fact]
    public void AnUnknownShortcutIsIgnoredAndLogged()
    {
        var log = new List<string>();
        var warnings = new List<string>();
        var (channel, stack) = Build(log, new FakeEditorFocus(() => { }), warnings.Add);

        channel.RaiseMessage(Envelope.Create(EnvelopeKind.Event, Shortcut.MessageType, new Shortcut { Chord = "Ctrl+Shift+Q" }));

        Assert.Empty(log);
        Assert.True(stack.CanUndo);
        Assert.Contains("Ctrl+Shift+Q", Assert.Single(warnings));
    }

    [Fact]
    public void CtrlZUndoesTheLastCommand()
    {
        var log = new List<string>();
        var (channel, stack) = Build(log, new FakeEditorFocus(() => { }));

        channel.RaiseMessage(Envelope.Create(EnvelopeKind.Event, Shortcut.MessageType, new Shortcut { Chord = "Ctrl+Z" }));

        Assert.Equal(["shortcut"], log);
        Assert.False(stack.CanUndo);
    }
}

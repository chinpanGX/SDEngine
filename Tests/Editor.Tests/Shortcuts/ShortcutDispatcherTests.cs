using SDEngine.Editor.Core.Data;
using SDEngine.Editor.Core.Protocol;
using SDEngine.Editor.Core.SceneView;
using SDEngine.Editor.Core.Selection;
using SDEngine.Editor.Core.Shell;
using SDEngine.Editor.Core.Shortcuts;
using SDEngine.Editor.Core.Sync;
using SDEngine.Editor.Tests.Fakes;
using Xunit;

namespace SDEngine.Editor.Tests.Shortcuts;

// FR-EDT-07 の受け入れ条件 1: ランタイムから届いた Shortcut メッセージが、エディタのコマンド（ツールの切替、Undo、保存など）を呼ぶ。
public sealed class ShortcutDispatcherTests
{
    [Theory]
    [InlineData("Q", TransformTool.Hand)]
    [InlineData("W", TransformTool.Move)]
    [InlineData("E", TransformTool.Rotate)]
    [InlineData("R", TransformTool.Scale)]
    public void ShortcutMessageFromRuntimeSwitchesTool(string chord, TransformTool expected)
    {
        var fixture = new ShortcutFixture();
        // 初期値の Move と同じにならないように、先に別のツールにする。
        fixture.Tools.SelectTool(expected == TransformTool.Rotate ? TransformTool.Scale : TransformTool.Rotate);
        var dispatcher = new ShortcutDispatcher(fixture.Map, _ => { });

        dispatcher.Handle(new Shortcut { Chord = chord });

        Assert.Equal(expected, fixture.Tools.Current);
    }

    [Theory]
    [InlineData("Ctrl+Z", "Undo")]
    [InlineData("Ctrl+Y", "Redo")]
    [InlineData("Ctrl+S", "Save")]
    [InlineData("F2", "Rename")]
    [InlineData("Ctrl+D", "Duplicate")]
    [InlineData("Delete", "Delete")]
    [InlineData("F", "FocusSelection")]
    public void ShortcutMessageCallsItsCommand(string chord, string command)
    {
        var fixture = new ShortcutFixture();

        new ShortcutDispatcher(fixture.Map, _ => { }).Handle(new Shortcut { Chord = chord });

        Assert.Equal(1, fixture.Commands[command].ExecuteCount);
        Assert.Equal(1, fixture.Commands.Values.Sum(c => c.ExecuteCount));
    }

    [Fact]
    public void TheMapHasExactlyTheElevenChords()
    {
        var fixture = new ShortcutFixture();

        Assert.Equal(11, ShortcutMap.Chords.Count);
        Assert.Equal(11, fixture.Map.Commands.Count);
        foreach (var chord in ShortcutMap.Chords)
        {
            Assert.True(fixture.Map.TryGet(KeyChord.Parse(chord), out _), chord);
        }
    }

    [Fact]
    public void UnknownChordIsIgnoredAndLogged()
    {
        var fixture = new ShortcutFixture();
        var warnings = new List<string>();
        var dispatcher = new ShortcutDispatcher(fixture.Map, warnings.Add);

        Assert.False(dispatcher.Dispatch("G"));
        Assert.False(dispatcher.Dispatch("Ctrl+Q"));
        Assert.False(dispatcher.Dispatch(""));

        Assert.Equal(3, warnings.Count);
        Assert.Equal(0, fixture.Commands.Values.Sum(c => c.ExecuteCount));
    }

    [Fact]
    public void ShortcutArrivesThroughTheRouter()
    {
        var fixture = new ShortcutFixture();
        var router = new RuntimeEventRouter(fixture.Channel);
        new ShortcutDispatcher(fixture.Map, _ => { }).Attach(router);

        fixture.Channel.RaiseMessage(Envelope.Create(EnvelopeKind.Event, Shortcut.MessageType, new Shortcut { Chord = "Ctrl+S" }));

        Assert.Equal(1, fixture.Commands["Save"].ExecuteCount);
    }

    [Fact]
    public void FocusSelectionCommandSendsFocusSelectionOnlyWithASelection()
    {
        var channel = new FakeRuntimeChannel(connected: true);
        var selection = new SelectionService();
        var command = new FocusSelectionCommand(selection, channel);

        command.Execute(null);
        Assert.Empty(channel.Sent<FocusSelection>());
        Assert.False(command.CanExecute(null));

        var entity = new EntityId(Guid.NewGuid());
        selection.Set([entity], entity);
        command.Execute(null);

        var sent = Assert.Single(channel.Sent<FocusSelection>());
        Assert.Equal(SceneViewViewModel.SceneViewId, sent.ViewId);
    }
}

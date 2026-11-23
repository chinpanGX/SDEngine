using SDEngine.Editor.Core.Data;
using SDEngine.Editor.Core.Protocol;
using SDEngine.Editor.Core.Selection;
using SDEngine.Editor.Tests.Fakes;
using Xunit;

namespace SDEngine.Editor.Tests;

// FR-EDT-10: 選択の変更を SetSelection としてランタイムへ送る。
public class SelectionSyncTests
{
    private static readonly EntityId A = EntityId.Parse("000000000000000000000000000000a1");
    private static readonly EntityId B = EntityId.Parse("000000000000000000000000000000b2");

    [Fact]
    public void Change_is_sent_as_SetSelection_with_ids_and_primary()
    {
        var channel = new FakeRuntimeChannel(connected: true);
        var selection = new SelectionService();
        using var sync = new SelectionSync(selection, channel);

        selection.Set([A, B], A);

        var sent = channel.LastSent<SetSelection>();
        Assert.Equal([A.ToString(), B.ToString()], sent.Ids);
        Assert.Equal(A.ToString(), sent.Primary);
        Assert.Equal(EnvelopeKind.Command, channel.SentEnvelopes[^1].Kind);
    }

    [Fact]
    public void Empty_selection_is_sent_with_an_empty_primary()
    {
        var channel = new FakeRuntimeChannel(connected: true);
        var selection = new SelectionService();
        using var sync = new SelectionSync(selection, channel);
        selection.Set([A], A);

        selection.Clear();

        var sent = channel.LastSent<SetSelection>();
        Assert.Empty(sent.Ids);
        Assert.Equal("", sent.Primary);
    }

    [Fact]
    public void Nothing_is_sent_while_not_connected_and_the_current_selection_is_sent_on_connect()
    {
        var channel = new FakeRuntimeChannel(connected: false);
        var selection = new SelectionService();
        using var sync = new SelectionSync(selection, channel);

        selection.Set([A], A);
        Assert.Empty(channel.Sent<SetSelection>());

        channel.RaiseConnected();

        Assert.Equal([A.ToString()], channel.LastSent<SetSelection>().Ids);
        Assert.Equal(A.ToString(), channel.LastSent<SetSelection>().Primary);
    }

    [Fact]
    public void Reconnect_sends_the_current_selection_again()
    {
        var channel = new FakeRuntimeChannel(connected: true);
        var selection = new SelectionService();
        using var sync = new SelectionSync(selection, channel);
        selection.Set([B], B);

        channel.RaiseDisconnected();
        channel.RaiseConnected();

        var all = channel.Sent<SetSelection>();
        Assert.Equal(2, all.Count);
        Assert.Equal([B.ToString()], all[1].Ids);
    }

    [Fact]
    public void After_Dispose_nothing_is_sent()
    {
        var channel = new FakeRuntimeChannel(connected: true);
        var selection = new SelectionService();
        var sync = new SelectionSync(selection, channel);
        sync.Dispose();

        selection.Set([A], A);

        Assert.Empty(channel.Sent<SetSelection>());
    }
}
using System.Text.Json.Nodes;
using SDEngine.Editor.Core.Data;
using SDEngine.Editor.Core.Protocol;
using SDEngine.Editor.Core.SceneView;
using SDEngine.Editor.Core.Selection;
using SDEngine.Editor.Core.Sync;
using SDEngine.Editor.Tests.Fakes;
using Xunit;

namespace SDEngine.Editor.Tests.SceneView;

// FR-SV-04: クリック選択の結果（Picked）を、選択に反映する。
public sealed class ScenePickHandlerTests
{
    private static readonly EntityId IdA = EntityId.Parse("000000000000000000000000000000a1");
    private static readonly EntityId IdB = EntityId.Parse("000000000000000000000000000000b2");
    private static readonly EntityId IdC = EntityId.Parse("000000000000000000000000000000c3");

    private static Picked Pick(EntityId? id, bool ctrl = false, bool shift = false) =>
        new() { Guid = id is null ? null : JsonValue.Create(id.Value.ToString()), Ctrl = ctrl, Shift = shift };

    [Fact]
    public void ClickWithoutModifiersReplacesTheSelection()
    {
        var selection = new SelectionService();
        selection.Set([IdA], primary: IdA);

        new ScenePickHandler(selection, connected: () => true).OnPicked(Pick(IdB));

        Assert.Equal([IdB], selection.Selected);
        Assert.Equal(IdB, selection.Primary);
    }

    [Theory]
    [InlineData(true, false)]
    [InlineData(false, true)]
    [InlineData(true, true)]
    public void CtrlOrShiftClickAddsAndRemoves(bool ctrl, bool shift)
    {
        var selection = new SelectionService();
        selection.Set([IdA], primary: IdA);
        var picks = new ScenePickHandler(selection, connected: () => true);

        picks.OnPicked(Pick(IdB, ctrl, shift));
        Assert.Equal([IdA, IdB], selection.Selected);
        Assert.Equal(IdB, selection.Primary);

        // すでに選ばれているものは外す。
        picks.OnPicked(Pick(IdA, ctrl, shift));
        Assert.Equal([IdB], selection.Selected);
        Assert.Equal(IdB, selection.Primary);
    }

    [Fact]
    public void RemovingThePrimaryMakesTheLastRemainingOneThePrimary()
    {
        var selection = new SelectionService();
        selection.Set([IdA, IdB, IdC], primary: IdC);

        new ScenePickHandler(selection, connected: () => true).OnPicked(Pick(IdC, ctrl: true));

        Assert.Equal([IdA, IdB], selection.Selected);
        Assert.Equal(IdB, selection.Primary);
    }

    [Fact]
    public void RemovingTheOnlyEntityLeavesAnEmptySelectionWithoutAPrimary()
    {
        var selection = new SelectionService();
        selection.Set([IdA], primary: IdA);

        new ScenePickHandler(selection, connected: () => true).OnPicked(Pick(IdA, shift: true));

        Assert.Empty(selection.Selected);
        Assert.Null(selection.Primary);
    }

    [Fact]
    public void ClickOnNothingWithoutModifiersClearsTheSelection()
    {
        var selection = new SelectionService();
        selection.Set([IdA, IdB], primary: IdA);

        new ScenePickHandler(selection, connected: () => true).OnPicked(Pick(null));

        Assert.Empty(selection.Selected);
        Assert.Null(selection.Primary);
    }

    [Theory]
    [InlineData(true, false)]
    [InlineData(false, true)]
    public void ClickOnNothingWithCtrlOrShiftKeepsTheSelection(bool ctrl, bool shift)
    {
        var selection = new SelectionService();
        selection.Set([IdA, IdB], primary: IdA);

        new ScenePickHandler(selection, connected: () => true).OnPicked(Pick(null, ctrl, shift));

        Assert.Equal([IdA, IdB], selection.Selected);
        Assert.Equal(IdA, selection.Primary);
    }

    [Fact]
    public void AGuidThatIsNotAnEntityIdIsTreatedAsNothing()
    {
        var selection = new SelectionService();
        selection.Set([IdA], primary: IdA);

        new ScenePickHandler(selection, connected: () => true).OnPicked(new Picked { Guid = JsonValue.Create("not-a-guid") });

        Assert.Empty(selection.Selected);
    }

    [Fact]
    public void WhileTheRuntimeIsStopped_NothingChanges()
    {
        var selection = new SelectionService();
        selection.Set([IdA], primary: IdA);
        var changes = 0;
        selection.Changed += (_, _) => changes++;
        var connected = false;
        var picks = new ScenePickHandler(selection, () => connected);

        picks.OnPicked(Pick(IdB));
        picks.OnPicked(Pick(null));
        picks.OnPicked(Pick(IdB, ctrl: true));

        Assert.Equal([IdA], selection.Selected);
        Assert.Equal(0, changes);

        // つながったら、反映する。
        connected = true;
        picks.OnPicked(Pick(IdB));
        Assert.Equal([IdB], selection.Selected);
    }

    [Fact]
    public void ThePickedEventFromTheRuntime_ReachesTheHandlerThroughTheRouter()
    {
        var channel = new FakeRuntimeChannel(connected: true);
        using var router = new RuntimeEventRouter(channel);
        var selection = new SelectionService();
        new ScenePickHandler(selection, connected: () => true).Attach(router);

        channel.RaiseMessage(Envelope.Create(EnvelopeKind.Event, Picked.MessageType, new Picked { Guid = JsonValue.Create(IdB.ToString()), Ctrl = false, Shift = false }));

        Assert.Equal([IdB], selection.Selected);
        Assert.Equal(0, router.UnhandledCount);
    }
}

using System.Numerics;
using System.Text.Json.Nodes;
using SDEngine.Editor.Core.Data;
using SDEngine.Editor.Core.Inspector;
using SDEngine.Editor.Core.Protocol;
using SDEngine.Editor.Core.Sync;
using SDEngine.Editor.Tests.Fakes;
using Xunit;

namespace SDEngine.Editor.Tests;

// 並べる部品が決めた値の置き場: 受け手につながること、最後の 1 つだけを持つこと、壊れた値を無視すること。
public sealed class UiDrivenRectStoreTests
{
    private static Envelope Message(string entity, JsonNode? position, JsonNode? size, JsonNode? parent)
    {
        return Envelope.Create(
            EnvelopeKind.Event, UiDrivenRect.MessageType,
            new UiDrivenRect { Entity = entity, AnchoredPosition = position, SizeDelta = size, ParentSize = parent });
    }

    private static (FakeRuntimeChannel Channel, UiDrivenRectStore Store, List<EntityId> Changes) Make()
    {
        var channel = new FakeRuntimeChannel(connected: true);
        var store = new UiDrivenRectStore();
        store.Attach(new RuntimeEventRouter(channel));
        var changes = new List<EntityId>();
        store.Changed += changes.Add;
        return (channel, store, changes);
    }

    [Fact]
    public void KeepsTheLastRectOfOneEntity()
    {
        var (channel, store, changes) = Make();
        var (a, b) = (EntityId.NewId(), EntityId.NewId());

        channel.RaiseMessage(Message(
            a.ToString(), RectTransformFixture.Vec(1, 2), RectTransformFixture.Vec(3, 4), RectTransformFixture.Vec(5, 6)));
        channel.RaiseMessage(Message(
            b.ToString(), RectTransformFixture.Vec(35, -40), RectTransformFixture.Vec(50, 20), RectTransformFixture.Vec(400, 200)));

        Assert.False(store.TryGet(a, out _, out _, out _));
        Assert.True(store.TryGet(b, out var position, out var size, out var parent));
        Assert.Equal(new Vector2(35, -40), position);
        Assert.Equal(new Vector2(50, 20), size);
        Assert.Equal(new Vector2(400, 200), parent);
        Assert.Equal([a, b], changes);
    }

    [Fact]
    public void BrokenMessagesAreIgnored()
    {
        var (channel, store, changes) = Make();
        var a = EntityId.NewId();
        channel.RaiseMessage(Message(
            a.ToString(), RectTransformFixture.Vec(1, 2), RectTransformFixture.Vec(3, 4), RectTransformFixture.Vec(5, 6)));

        channel.RaiseMessage(Message(
            "not a guid", RectTransformFixture.Vec(9, 9), RectTransformFixture.Vec(9, 9), RectTransformFixture.Vec(9, 9)));
        channel.RaiseMessage(Message(
            a.ToString(), JsonValue.Create("left"), RectTransformFixture.Vec(9, 9), RectTransformFixture.Vec(9, 9)));
        channel.RaiseMessage(Message(
            a.ToString(), RectTransformFixture.Vec(9, 9), new JsonArray(1, "x"), RectTransformFixture.Vec(9, 9)));
        channel.RaiseMessage(Message(a.ToString(), RectTransformFixture.Vec(9, 9), RectTransformFixture.Vec(9, 9), null));

        Assert.True(store.TryGet(a, out var position, out var size, out var parent));
        Assert.Equal(new Vector2(1, 2), position);
        Assert.Equal(new Vector2(3, 4), size);
        Assert.Equal(new Vector2(5, 6), parent);
        Assert.Equal([a], changes);
    }
}

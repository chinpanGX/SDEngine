using System.Numerics;
using System.Text.Json.Nodes;
using SDEngine.Editor.Core.Data;
using SDEngine.Editor.Core.Inspector;
using SDEngine.Editor.Core.Mathematics;
using SDEngine.Editor.Core.Protocol;
using Xunit;

namespace SDEngine.Editor.Tests;

/// <summary>再生中に選んだ UI のエンティティの Rect Transform。親子は Canvas、Panel、Child。Child を選ぶ。</summary>
public sealed partial class PlayEntityInspectorTests
{
    private const string LayoutGroup = "HorizontalLayoutGroup";

    private sealed record RectRig(Rig Rig, EntityId Canvas, EntityId Panel, EntityId Child, bool HasLayoutGroup)
    {
        public RectTransformEditorViewModel Editor =>
            (RectTransformEditorViewModel)Rig.Inspector.Components.Single(component => component.TypeName == "RectTransform").CustomEditor!;

        public RectTransformValues Stored => Rig.Edited.RectValues(Child);

        /// <summary>Child の値と、Panel と Canvas の祖先の値を渡す。Panel の実行中の大きさは (400, 200)。</summary>
        public void Arrive(Vector2 anchoredPosition, bool isLayoutEnabled = true)
        {
            var panel = new JsonObject
            {
                ["EntityInfo"] = Component("EntityInfo", ("name", JsonValue.Create("Panel"))),
                ["RectTransform"] = Json(RectTransformFixture.Rect(sizeDelta: new Vector2(400, 200))),
            };
            if (HasLayoutGroup)
            {
                panel[LayoutGroup] = Component(LayoutGroup, ("enabled", JsonValue.Create(isLayoutEnabled)));
            }
            Rig.Entities.Apply(new PlayEntityValues
            {
                Entity = Child.ToString(),
                Components = new JsonObject
                {
                    ["EntityInfo"] = Component("EntityInfo", ("name", JsonValue.Create("Child"))),
                    ["Transform"] = Component("Transform"),
                    ["RectTransform"] = Json(RectTransformFixture.Rect(anchoredPosition: anchoredPosition, sizeDelta: new Vector2(100, 50))),
                },
                Ancestors =
                [
                    new PlayEntityAncestor { Entity = Panel.ToString(), Components = panel },
                    new PlayEntityAncestor
                    {
                        Entity = Canvas.ToString(),
                        Components = new JsonObject
                        {
                            ["EntityInfo"] = Component("EntityInfo", ("name", JsonValue.Create("Canvas"))),
                            ["RectTransform"] = Component("RectTransform"),
                            ["Canvas"] = Component("Canvas"),
                        },
                    },
                ],
            });
        }

        /// <summary>送った SetFields の fields。実行中だけのエンティティでは、EditPlayEntity の中の 1 つ。</summary>
        public JsonObject SentFields(bool isSpawned)
        {
            var sent = Assert.Single(Rig.Channel.SentEnvelopes);
            if (!isSpawned)
            {
                Assert.Equal(SetFields.MessageType, sent.Type);
                return FieldsOf(sent);
            }
            Assert.Equal(EditPlayEntity.MessageType, sent.Type);
            return FieldsOf(Assert.Single(Assert.Single(Rig.Channel.Sent<EditPlayEntity>()).Commands));
        }
    }

    /// <summary>データの Child は位置 (5, 20)、大きさ (100, 50)。データの Panel の大きさは既定値の (100, 100)。</summary>
    private static RectRig StartRect(bool isSpawned, bool hasLayoutGroup = false)
    {
        var rig = new Rig();
        var (canvas, panel, child) = (EntityId.NewId(), EntityId.NewId(), EntityId.NewId());
        string[] panelTypes = hasLayoutGroup ? ["Transform", "RectTransform", LayoutGroup] : ["Transform", "RectTransform"];
        if (!isSpawned)
        {
            canvas = rig.Edited.AddUi("Canvas", null, RectTransformFixture.Rect(), RectTransformFixture.Component("Canvas")).Id;
            ComponentData[] panelExtra = hasLayoutGroup
                ? [RectTransformFixture.Rect(), RectTransformFixture.Component(LayoutGroup)]
                : [RectTransformFixture.Rect()];
            panel = rig.Edited.AddUi("Panel", canvas, panelExtra).Id;
            child = rig.Edited.AddUi(
                "Child", panel, RectTransformFixture.Rect(anchoredPosition: new Vector2(5, 20), sizeDelta: new Vector2(100, 50))).Id;
            rig.Edited.MarkSaved();
        }
        rig.Hierarchy.Apply(new PlayHierarchy
        {
            Reset = true,
            Scenes = [new PlaySceneItem { Handle = 0, Name = "A", IsActive = true, IsLoaded = true }],
            Entities =
            [
                new PlayEntityItem { Id = rig.Cube.ToString(), Index = 0, Name = "Cube", Components = ["Transform"] },
                new PlayEntityItem
                {
                    Id = canvas.ToString(), Index = 1, Name = "Canvas", Components = ["Transform", "RectTransform", "Canvas"],
                },
                new PlayEntityItem { Id = panel.ToString(), Parent = canvas.ToString(), Index = 0, Name = "Panel", Components = panelTypes },
                new PlayEntityItem
                {
                    Id = child.ToString(), Parent = panel.ToString(), Index = 0, Name = "Child", Components = ["Transform", "RectTransform"],
                },
            ],
        });
        rig.Select(child);
        rig.Channel.Clear();
        return new RectRig(rig, canvas, panel, child, hasLayoutGroup);
    }

    [Fact]
    public void EditedRect_ShowsRunningValues()
    {
        var rect = StartRect(isSpawned: false);

        rect.Arrive(new Vector2(1, 7));

        Assert.Equal(1f, rect.Editor.Horizontal.Components[0].Value);
        Assert.Equal(7f, rect.Editor.Vertical.Components[0].Value);
        Assert.Equal(new Vector2(5, 20), rect.Stored.AnchoredPosition);
        Assert.Empty(rect.Rig.Channel.SentEnvelopes);
    }

    [Theory]
    [InlineData("stored")]
    [InlineData("shown")]
    [InlineData("pivot")]
    public void EditedRect_WritesWhatDiffersFromTheShownValue(string what)
    {
        var rect = StartRect(isSpawned: false);
        rect.Arrive(new Vector2(1, 7));
        var editor = rect.Editor;

        switch (what)
        {
            case "stored":
                // データと同じ値でも、見えている値と違えば書く。
                editor.Horizontal.Components[0].Commit(5f);
                var position = Assert.Single(rect.SentFields(isSpawned: false));
                Assert.Equal("anchoredPosition.0", position.Key);
                Assert.Equal(5.0, position.Value!.GetValue<double>());
                Assert.Equal(5f, rect.Editor.Horizontal.Components[0].Value);
                Assert.Equal(7f, rect.Editor.Vertical.Components[0].Value);
                Assert.Equal(new Vector2(5, 20), rect.Stored.AnchoredPosition);
                Assert.Equal(1, rect.Rig.Undo.UndoCount);
                break;
            case "shown":
                editor.Horizontal.Components[0].Commit(1f);
                Assert.Empty(rect.Rig.Channel.SentEnvelopes);
                Assert.Equal(0, rect.Rig.Undo.UndoCount);
                break;
            default:
                // 見えている値（x = 1、幅 100）から計算する。データの値（x = 5）からだと -45 になる。
                editor.Pivot.Components[0].Commit(0f);
                var fields = rect.SentFields(isSpawned: false);
                Assert.Equal(["anchoredPosition.0", "pivot.0"], fields.Select(pair => pair.Key).Order(StringComparer.Ordinal));
                Assert.Equal(0.0, fields["pivot.0"]!.GetValue<double>());
                Assert.Equal(-49.0, fields["anchoredPosition.0"]!.GetValue<double>());
                Assert.Equal(20f, rect.Stored.AnchoredPosition.Y);
                break;
        }
    }

    [Theory]
    [InlineData(true)]
    [InlineData(false)]
    public void RunningRect_UsesTheRunningParentSize(bool isSpawned)
    {
        var rect = StartRect(isSpawned);
        rect.Arrive(new Vector2(10, 20));

        rect.Editor.AnchorMin.Components[0].Commit(0f);

        // 親の幅を、実行中の 400 で計算する。データと既定値の 100 だと、35 と -50 になる。
        var fields = rect.SentFields(isSpawned);
        Assert.Equal(["anchorMin.0", "anchoredPosition.0", "sizeDelta.0"], fields.Select(pair => pair.Key).Order(StringComparer.Ordinal));
        Assert.Equal(0.0, fields["anchorMin.0"]!.GetValue<double>());
        Assert.Equal(110.0, fields["anchoredPosition.0"]!.GetValue<double>());
        Assert.Equal(-100.0, fields["sizeDelta.0"]!.GetValue<double>());
    }

    [Theory]
    [InlineData(true)]
    [InlineData(false)]
    public void RunningRect_FollowsTheRunningLayoutGroup(bool isSpawned)
    {
        var rect = StartRect(isSpawned, hasLayoutGroup: true);

        rect.Arrive(new Vector2(10, 20), isLayoutEnabled: false);

        Assert.True(rect.Editor.Horizontal.Components[0].IsEnabled);
        Assert.False(rect.Editor.Driven.IsVisible);

        // Child の値は同じ。祖先の値だけが変わる。
        rect.Arrive(new Vector2(10, 20), isLayoutEnabled: true);

        Assert.False(rect.Editor.Horizontal.Components[0].IsEnabled);
        Assert.True(rect.Editor.Driven.IsVisible);
        Assert.Empty(rect.Rig.Channel.SentEnvelopes);
    }
}

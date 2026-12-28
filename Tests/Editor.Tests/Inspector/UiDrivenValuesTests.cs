using System.Text.Json.Nodes;
using SDEngine.Editor.Core.Data;
using SDEngine.Editor.Core.Inspector;
using Xunit;

namespace SDEngine.Editor.Tests;

// 並べる部品が決める値: 親の Layout Group、自分の Content Size Fitter、並べない子、Canvas の外。
public sealed class UiDrivenValuesTests
{
    private const UiDrivenFields Position = UiDrivenFields.PositionX | UiDrivenFields.PositionY;
    private const UiDrivenFields All = Position | UiDrivenFields.Width | UiDrivenFields.Height;
    private const string Vertical = "VerticalLayoutGroup";
    private const string Fitter = "ContentSizeFitter";

    private static (string, JsonNode?) On(string field, bool value = true) => (field, JsonValue.Create(value));

    private static ComponentData Group(string type, bool width = false, bool height = false)
    {
        return RectTransformFixture.Component(type, On("childControlWidth", width), On("childControlHeight", height));
    }

    private static ComponentData Fit(string horizontal, string vertical)
    {
        return RectTransformFixture.Component(Fitter, ("horizontalFit", JsonValue.Create(horizontal)), ("verticalFit", JsonValue.Create(vertical)));
    }

    private static (SceneDocument Scene, EntityData Canvas) Canvas(params ComponentData[] extra)
    {
        var scene = new SceneDocument();
        return (scene, scene.AddUi("Canvas", null, [RectTransformFixture.Rect(), RectTransformFixture.Component("Canvas"), .. extra]));
    }

    // 根の Canvas の子に親、その子に Rect Transform を持つ子を置く。
    private static (SceneDocument Scene, EntityData Parent, EntityData Child) Pair(ComponentData[] parentParts, params ComponentData[] childParts)
    {
        var (scene, canvas) = Canvas();
        var parent = scene.AddUi("Parent", canvas.Id, [RectTransformFixture.Rect(), .. parentParts]);
        return (scene, parent, scene.AddUi("Child", parent.Id, [RectTransformFixture.Rect(), .. childParts]));
    }

    [Fact]
    public void LinearGroupDrivesThePositionAndControlledSizes()
    {
        foreach (var type in new[] { Vertical, "HorizontalLayoutGroup" })
        {
            foreach (var (width, height) in new[] { (false, false), (true, false), (false, true), (true, true) })
            {
                var (scene, _, child) = Pair([Group(type, width, height)]);

                var (fields, sources) = UiDrivenValues.Compute(scene, child.Id);

                Assert.Equal(Position | (width ? UiDrivenFields.Width : 0) | (height ? UiDrivenFields.Height : 0), fields);
                Assert.Equal([type], sources);
            }
        }
    }

    [Fact]
    public void GridDrivesEverything()
    {
        var (scene, _, child) = Pair([RectTransformFixture.Component("GridLayoutGroup")]);

        var (fields, sources) = UiDrivenValues.Compute(scene, child.Id);

        Assert.Equal(All, fields);
        Assert.Equal(["GridLayoutGroup"], sources);
    }

    [Fact]
    public void FitterDrivesItsOwnSize()
    {
        var (scene, _, child) = Pair([], Fit("Unconstrained", "PreferredSize"));

        var (fields, sources) = UiDrivenValues.Compute(scene, child.Id);

        Assert.Equal(UiDrivenFields.Height, fields);
        Assert.Equal([Fitter], sources);
    }

    [Fact]
    public void BothSourcesAreListed()
    {
        var (scene, _, child) = Pair([Group(Vertical, width: true)], Fit("Unconstrained", "PreferredSize"));

        var (fields, sources) = UiDrivenValues.Compute(scene, child.Id);

        Assert.Equal(All, fields);
        Assert.Equal([Vertical, Fitter], sources);
    }

    [Fact]
    public void GroupOnARootCanvasWithoutARectDrivesItsChildren()
    {
        var scene = new SceneDocument();
        var canvas = scene.AddUi("Canvas", null, RectTransformFixture.Component("Canvas"), Group(Vertical, width: true));
        var child = scene.AddUi("Child", canvas.Id, RectTransformFixture.Rect());

        var (fields, sources) = UiDrivenValues.Compute(scene, child.Id);

        Assert.Equal(Position | UiDrivenFields.Width, fields);
        Assert.Equal([Vertical], sources);
    }

    [Fact]
    public void ParentWithoutARectBelowTheRootCanvasDrivesNothing()
    {
        var (scene, canvas) = Canvas();
        var parent = scene.AddUi("Parent", canvas.Id, Group(Vertical, width: true));
        var child = scene.AddUi("Child", parent.Id, RectTransformFixture.Rect());

        Assert.Equal(UiDrivenFields.None, UiDrivenValues.Compute(scene, child.Id).Fields);
    }

    [Fact]
    public void FitterIsListedEvenWhenTheGroupControlsTheSameAxes()
    {
        var (scene, _, child) = Pair([Group(Vertical, width: true, height: true)], Fit("PreferredSize", "PreferredSize"));

        var (fields, sources) = UiDrivenValues.Compute(scene, child.Id);

        Assert.Equal(All, fields);
        Assert.Equal([Vertical, Fitter], sources);
    }

    [Fact]
    public void FitterUnderAGridIsListedOnlyForTheVerticalFit()
    {
        const string Grid = "GridLayoutGroup";
        var vertical = Pair([RectTransformFixture.Component(Grid)], Fit("Unconstrained", "PreferredSize"));
        var fitted = UiDrivenValues.Compute(vertical.Scene, vertical.Child.Id);
        Assert.Equal(All, fitted.Fields);
        Assert.Equal([Grid, Fitter], fitted.Sources);

        var horizontal = Pair([RectTransformFixture.Component(Grid)], Fit("PreferredSize", "Unconstrained"));
        var cellOnly = UiDrivenValues.Compute(horizontal.Scene, horizontal.Child.Id);
        Assert.Equal(All, cellOnly.Fields);
        Assert.Equal([Grid], cellOnly.Sources);
    }

    [Fact]
    public void LeftOutChildrenAreNotDriven()
    {
        var ignored = Pair([Group(Vertical)], RectTransformFixture.Component("LayoutElement", On("ignoreLayout")));
        Assert.Equal(UiDrivenFields.None, UiDrivenValues.Compute(ignored.Scene, ignored.Child.Id).Fields);

        var inactive = Pair([Group(Vertical)]);
        inactive.Scene.SetFields(inactive.Child.Id, EntityInfoView.TypeName, [("isActive", JsonValue.Create(false))]);
        Assert.False(inactive.Scene.EntityInfo(inactive.Child.Id).IsActive);
        Assert.Equal(UiDrivenFields.None, UiDrivenValues.Compute(inactive.Scene, inactive.Child.Id).Fields);

        var disabled = Pair([RectTransformFixture.Component(Vertical, On("enabled", false))]);
        var (fields, sources) = UiDrivenValues.Compute(disabled.Scene, disabled.Child.Id);
        Assert.Equal(UiDrivenFields.None, fields);
        Assert.Empty(sources);

        var disabledElement = Pair(
            [Group(Vertical)], RectTransformFixture.Component("LayoutElement", On("enabled", false), On("ignoreLayout")));
        Assert.Equal(Position, UiDrivenValues.Compute(disabledElement.Scene, disabledElement.Child.Id).Fields);
    }

    [Fact]
    public void RootCanvasIsNotDriven()
    {
        var (scene, canvas) = Canvas(Fit("PreferredSize", "PreferredSize"));

        var (fields, sources) = UiDrivenValues.Compute(scene, canvas.Id);

        Assert.Equal(UiDrivenFields.None, fields);
        Assert.Empty(sources);
    }

    [Fact]
    public void OutsideACanvasNothingIsDriven()
    {
        var scene = new SceneDocument();
        var parent = scene.AddUi("Parent", null, RectTransformFixture.Rect(), Group(Vertical, width: true));
        var child = scene.AddUi("Child", parent.Id, RectTransformFixture.Rect(), Fit("Unconstrained", "PreferredSize"));

        var outside = UiDrivenValues.Compute(scene, child.Id);
        Assert.Equal(UiDrivenFields.None, outside.Fields);
        Assert.Empty(outside.Sources);

        var canvas = scene.AddUi("Canvas", null, RectTransformFixture.Rect(), RectTransformFixture.Component("Canvas"));
        scene.Reparent(parent.Id, canvas.Id, 0);

        var inside = UiDrivenValues.Compute(scene, child.Id);
        Assert.Equal(All, inside.Fields);
        Assert.Equal([Vertical, Fitter], inside.Sources);
    }

    [Fact]
    public void MissingEntityIsNotDriven()
    {
        var (scene, _, child) = Pair([Group(Vertical, width: true, height: true)]);
        var grandchild = scene.AddUi("Grandchild", child.Id, RectTransformFixture.Rect());
        Assert.True(UiDrivenValues.IsParentSizeDriven(scene, grandchild.Id));
        scene.DestroyEntity(child.Id);

        var (fields, sources) = UiDrivenValues.Compute(scene, child.Id);

        Assert.Equal(UiDrivenFields.None, fields);
        Assert.Empty(sources);
        Assert.False(UiDrivenValues.IsParentSizeDriven(scene, child.Id));
    }
}

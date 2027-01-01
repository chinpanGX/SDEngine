using SDEngine.Editor.Core.Assets;
using SDEngine.Editor.Core.Inspector;
using SDEngine.Editor.Core.Inspector.Animator;
using SDEngine.Editor.Core.Project;
using Xunit;

namespace SDEngine.Editor.Tests.Inspector;

/// <summary>状態の Inspector と、遷移の一覧の ViewModel。</summary>
public sealed class AnimatorStateInspectorTests
{
    private const long Idle = AnimatorInspectorFixture.Idle;
    private const long Walk = AnimatorInspectorFixture.Walk;

    private readonly AnimatorInspectorFixture _f = new();

    private static AnimatorStateInspectorViewModel Open(
        AnimatorInspectorFixture fixture, long state = Idle, AssetReferenceCatalog? assets = null)
    {
        return new AnimatorStateInspectorViewModel(fixture.Document, fixture.Undo, state, assets, (_, _) => { });
    }

    private static AssetDragData Clip(string type = AssetTypeResolver.AnimationClip, long fileId = 0)
    {
        return new AssetDragData(AssetGuid.NewId(), fileId, type);
    }

    [Fact]
    public void EveryStateField_IsUndoneOnce()
    {
        var model = Open(_f);
        _f.AssertUndoneOnce("Name", () => model.Name = "Run");
        _f.AssertUndoneOnce("Motion", () => model.AssignMotion(Clip()));
        _f.AssertUndoneOnce("Speed", () => model.Speed = 2);
        _f.AssertUndoneOnce("SpeedParameter", () => model.SpeedParameterIndex = 1);
        _f.AssertUndoneOnce("Loop", () => model.Loop = false);
        Assert.Equal(("Idle", "None", 1f, 0, true), (model.Name, model.MotionName, model.Speed, model.SpeedParameterIndex, model.Loop));

        _f.AssertUnchanged(() =>
        {
            model.Name = "Idle";
            model.AssignMotion(null);
            model.Speed = 1;
            model.SpeedParameterIndex = 0;
            model.Loop = true;
        });
    }

    [Fact]
    public void StateName_AvoidsTheSameName()
    {
        var model = Open(_f, Walk);
        model.Name = "Idle";
        Assert.Equal("Idle 0", model.Name);
        Assert.Equal("Idle 0", _f.Data.States[1].Name);
        Assert.Equal(1, _f.Undo.UndoCount);
        Assert.Empty(model.Message);

        var notified = 0;
        model.PropertyChanged += (_, e) => notified += e.PropertyName == nameof(model.Name) ? 1 : 0;
        _f.AssertUnchanged(() => model.Name = string.Empty);
        Assert.Equal(1, notified);
        Assert.Equal("Idle 0", model.Name);
        Assert.Empty(model.Message);
    }

    [Fact]
    public void RefusedSpeed_RestoresTheField()
    {
        var model = Open(_f);
        var notified = false;
        model.PropertyChanged += (_, e) => notified |= e.PropertyName == nameof(model.Speed);
        _f.AssertUnchanged(() => model.Speed = float.NaN);
        Assert.Equal(1, model.Speed);
        Assert.NotEmpty(model.Message);
        Assert.True(notified);

        model.Speed = -2;
        Assert.Equal(-2, _f.Data.States[0].Speed);
        Assert.Empty(model.Message);
    }

    [Fact]
    public void InvalidSpeedParameter_CanBeReplaced()
    {
        foreach (var (name, label, choice, expected) in new[]
        {
            ("Gone", "Gone（無い）", 1, "Speed"), ("Gone", "Gone（無い）", 0, null), ("Count", "Count（Float でない）", 1, "Speed"),
        })
        {
            var sample = AnimatorInspectorFixture.Sample();
            var f = new AnimatorInspectorFixture(sample with { States = [sample.States[0] with { SpeedParameter = name }, sample.States[1]] });
            f.AssertUnchanged(() =>
            {
                var opened = Open(f);
                Assert.Equal(["None", "Speed", label], opened.SpeedParameters);
                Assert.Equal(2, opened.SpeedParameterIndex);
                opened.SpeedParameterIndex = -1;
                Assert.Equal(2, opened.SpeedParameterIndex);
            });

            var model = Open(f);
            model.SpeedParameterIndex = choice;
            Assert.Equal(expected, f.Data.States[0].SpeedParameter);
            Assert.Equal(["None", "Speed"], model.SpeedParameters);
            Assert.Equal(choice, model.SpeedParameterIndex);
            Assert.Equal(1, f.Undo.UndoCount);
        }
    }

    [Fact]
    public void MotionPicker_ListsOnlyAnimationClips()
    {
        using var files = new AssetProject();
        files.Write("Assets/Walk.vrma");
        files.Write("Assets/Hero.glb");
        files.Database.Refresh();
        var catalog = new AssetReferenceCatalog(files.Database, new PhysicalAssetFileSystem(files.Root));
        var model = Open(_f, assets: catalog);
        Assert.Equal("None", model.MotionName);

        var picker = model.CreateMotionPicker();
        Assert.Equal(["None", "Walk"], picker.Items.Select(item => item.Name));
        picker.Choose(picker.Items[1]);

        Assert.True(files.Database.TryGetGuid("Assets/Walk.vrma", out var guid));
        Assert.Equal(new AnimatorMotionReference(0, guid.ToString(), 3), _f.Data.States[0].Motion);
        Assert.Equal("Walk", model.MotionName);

        Assert.False(model.CanAcceptMotion(Clip(AssetTypeResolver.Model)));
        Assert.False(model.CanAcceptMotion(Clip(fileId: 1)));
        Assert.True(model.CanAcceptMotion(Clip()));
        _f.AssertUnchanged(() => model.AssignMotion(Clip(AssetTypeResolver.Model)));

        model.AssignMotion(Clip());
        Assert.Equal("Missing", model.MotionName);
        Assert.Equal(_f.Data.States[0].Motion!.Guid, Open(_f).MotionName);
    }

    [Fact]
    public void Refresh_WithoutTheTarget_DoesNothing()
    {
        using var model = Open(_f);
        _f.Change(data => AnimatorControllerEdit.RemoveState(data, Idle));
        Assert.Equal("Idle", model.Name);
        Assert.Equal(2, model.Transitions.Items.Count);
        _f.AssertUnchanged(() =>
        {
            model.Name = "Run";
            model.Speed = 3;
            model.Transitions.Items[0].RemoveCommand.Execute(null);
        });

        _f.Undo.Undo();
        _f.Change(data => AnimatorControllerEdit.SetState(data, Idle, state => state with { Name = "Run", Speed = 3 }));
        _f.Change(data => AnimatorControllerEdit.RemoveTransition(data, AnimatorInspectorFixture.FromIdle, 0));
        Assert.Equal(("Run", 3f), (model.Name, model.Speed));
        Assert.Equal("Run → Exit", Assert.Single(model.Transitions.Items).Title);
    }

    [Fact]
    public void TransitionList_BelongsToTheStateInspector()
    {
        var model = Open(_f);
        model.Dispose();
        model.Dispose();
        _f.Change(data => AnimatorControllerEdit.AddTransition(data, AnimatorInspectorFixture.FromIdle, 999, Walk));
        Assert.Equal(2, model.Transitions.Items.Count);
        _f.AssertUnchanged(() => model.Speed = 5);
    }

    [Fact]
    public void TransitionList_ReportsTheChosenTransition()
    {
        List<(TransitionOwner, long)> chosen = [];
        using var list = new AnimatorTransitionListViewModel(
            _f.Document, _f.Undo, TransitionOwner.Entry, (owner, fileId) => chosen.Add((owner, fileId)));
        Assert.Equal(["Entry → Walk", "Entry → Idle"], list.Items.Select(item => item.Title));
        Assert.Equal([(false, true), (true, false)], list.Items.Select(item => (item.CanMoveUp, item.CanMoveDown)));
        list.SelectedItem = list.Items[1];
        list.SelectedItem = null;
        Assert.Equal([(TransitionOwner.Entry, 402L)], chosen);
    }
}

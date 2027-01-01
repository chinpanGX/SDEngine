using SDEngine.Editor.Core.Assets;
using SDEngine.Editor.Core.AudioMixer;
using SDEngine.Editor.Core.Data;
using SDEngine.Editor.Core.Hierarchy;
using SDEngine.Editor.Core.Inspector.Fields;
using SDEngine.Editor.Core.Inspector.RenderPipeline;
using SDEngine.Editor.Core.Inspector;
using SDEngine.Editor.Core.Logging;
using SDEngine.Editor.Core.Project;
using SDEngine.Editor.Core.Selection;
using SDEngine.Editor.Core.Sync;
using SDEngine.Editor.Core.Undo;
using SDEngine.Editor.Tests.Fakes;
using SDEngine.Editor.Tests.PrefabFiles;
using System.Globalization;
using System.Text.Json.Nodes;
using Xunit;

namespace SDEngine.Editor.Tests.Project;

public sealed class AudioMixerGroupUsageTests
{
    private const long A = AudioMixerSamples.A;
    private const long A1 = AudioMixerSamples.A1;
    private const long B = AudioMixerSamples.B;

    // 開いているシーンに A が 2 つと子の A1 が 1 つ。別のシーンに 3 つ、Prefab に 1 つ。
    private static (AudioMixerRig Rig, string Scene, string Prefab) Used()
    {
        var rig = new AudioMixerRig();
        rig.AddSource("One", A);
        rig.AddSource("Two", A);
        rig.AddSource("Child", A1);
        rig.AddSource("Other", B);
        rig.SaveScene("Assets/Open.scene");
        return (rig, rig.WriteClosedFile("Assets/Scenes/Closed.scene", A, 3), rig.WriteClosedFile("Assets/Closed.prefab", A, 1));
    }

    [Fact]
    public void DeletingAUsedGroup_AsksWithTheCounts()
    {
        var (rig, _, _) = Used();
        using var owned = rig;

        Assert.True(rig.Model.RemoveGroup(A));

        Assert.Equal([("A", 3, 4)], rig.Prompt.Calls);
    }

    [Fact]
    public void DeletingAUsedGroup_ClearsTheOutput_InOneUndo()
    {
        var (rig, _, _) = Used();
        using var owned = rig;

        Assert.True(rig.Model.RemoveGroup(A));

        Assert.Equal(1, rig.Undo.UndoCount);
        Assert.Equal(3, rig.Outputs().Count(output => output is null));
        Assert.Equal(B, rig.Outputs().Single(output => output is not null)!["fileID"]!.GetValue<long>());
        Assert.True(rig.Context.Scene.IsDirty);
        // 消したグループを指す参照が、開いているシーンに残らない。
        var live = rig.Data.Groups.Select(group => group.FileId).ToHashSet();
        Assert.Equal(0, rig.Usage.Count(rig.Mixer, new HashSet<long> { A, A1, AudioMixerSamples.A2 })!.Value.Open);
        Assert.DoesNotContain(A, live);

        rig.Undo.Undo();
        Assert.Contains(rig.Data.Groups, group => group.FileId == A);
        Assert.Equal(4, rig.Outputs().Count(output => output is not null));
        Assert.Equal(0, rig.Undo.UndoCount);
    }

    [Fact]
    public void DeletingAUsedGroup_LeavesClosedFiles()
    {
        var (rig, scene, prefab) = Used();
        using var owned = rig;
        var open = rig.Context.Files.Full("Assets/Open.scene");
        var before = new[] { scene, prefab, open }.Select(File.ReadAllBytes).ToList();

        Assert.True(rig.Model.RemoveGroup(A));

        Assert.Equal(before, new[] { scene, prefab, open }.Select(File.ReadAllBytes).ToList());
    }

    [Fact]
    public void DeletingAUsedGroup_CanBeRefused()
    {
        var (rig, _, _) = Used();
        using var owned = rig;
        rig.Prompt.Answer = false;
        var before = rig.Text;

        Assert.False(rig.Model.RemoveGroup(A));

        Assert.Single(rig.Prompt.Calls);
        Assert.Equal(before, rig.Text);
        Assert.Equal(0, rig.Undo.UndoCount);
        Assert.Equal(4, rig.Outputs().Count(output => output is not null));
        Assert.False(rig.Context.Scene.IsDirty);
    }

    [Theory]
    [InlineData(false)]
    [InlineData(true)]
    public void DeletingAUsedGroup_InPrefabMode_ClearsTheStashedScene(bool undoBeforeClosing)
    {
        using var rig = new AudioMixerRig();
        var context = rig.Context;
        context.Add("Box", null, AudioMixerRig.Source(rig.Mixer, A));
        var prefab = context.PathOfGuid(context.Creator.CreateFromEntity(context.Entity("Box"), "Assets")!.Value.Guid.ToString())!;
        context.Scene.DestroyEntity(context.Entity("Box").Id);
        rig.AddSource("One", A);
        var changed = rig.AddSource("Two", B);
        rig.AddSource("Child", A1);
        // シーンの履歴に、Output を A に替える編集を 1 つ積んでおく。
        rig.Undo.Execute(SetFieldsCommand.Create(
            context.Scene, changed, "AudioSource", ("output", new JsonObject { ["guid"] = rig.Mixer.ToString(), ["fileID"] = A })));
        rig.SaveScene("Assets/Open.scene");
        var closed = rig.WriteClosedFile("Assets/Closed.scene", A, 3);
        var closedBytes = File.ReadAllBytes(closed);
        Assert.True(rig.Undo.UndoCount > 0);
        Assert.True(context.Stage.Open(prefab));
        Assert.Contains("m_Output", File.ReadAllText(context.Files.Full(prefab)));

        Assert.True(rig.Model.RemoveGroup(A));

        Assert.Equal([("A", 4, 3)], rig.Prompt.Calls);
        if (undoBeforeClosing)
        {
            rig.Undo.Undo();
            Assert.True(context.Stage.Close());
            Assert.Contains(rig.Data.Groups, group => group.FileId == A);
            Assert.Equal(3, rig.Outputs().Count(output => output is not null));
            Assert.Contains("m_Output", File.ReadAllText(context.Files.Full(prefab)));
        }
        else
        {
            Assert.True(context.Stage.Close());
            Assert.Equal(3, rig.Outputs().Count);
            Assert.All(rig.Outputs(), Assert.Null);
            Assert.True(context.Scene.IsDirty);
            Assert.DoesNotContain("m_Output", File.ReadAllText(context.Files.Full(prefab)));
        }
        // 前の履歴の Undo で、消えたグループの参照が戻らない。
        Assert.Equal(0, rig.Undo.UndoCount);
        Assert.Equal(closedBytes, File.ReadAllBytes(closed));
    }

    [Fact]
    public void DeletingAnUnusedGroup_DoesNotAsk()
    {
        var (rig, _, _) = Used();
        using var owned = rig;

        Assert.True(rig.Model.RemoveGroup(AudioMixerSamples.A2));

        Assert.Empty(rig.Prompt.Calls);
        Assert.DoesNotContain(rig.Data.Groups, group => group.FileId == AudioMixerSamples.A2);
        Assert.Equal(4, rig.Outputs().Count(output => output is not null));
    }

    [Fact]
    public void SameFileId_InAnotherMixer_IsNotCounted()
    {
        using var rig = new AudioMixerRig();
        rig.Context.Files.Write("Assets/Other.mixer", AudioMixerSamples.EditorSample());
        rig.Context.Files.Database.Refresh();
        var other = rig.Context.Files.Guid("Assets/Other.mixer");
        rig.AddSource("One", A, other);
        var scene = new SceneDocument();
        scene.ReplaceAll(rig.Context.Scene.Entities().Select(entity => new EntityData(EntityId.NewId(), null, entity.Components)));
        rig.Context.Files.Write("Assets/Closed.scene", SceneYaml.Write(scene, PrefabTestContext.Schema));

        Assert.Equal(new AudioMixerUsageCount(0, 0), rig.Usage.Count(rig.Mixer, new HashSet<long> { A }));
        Assert.Equal(new AudioMixerUsageCount(1, 1), rig.Usage.Count(other, new HashSet<long> { A }));
        Assert.True(rig.Model.RemoveGroup(A));

        Assert.Empty(rig.Prompt.Calls);
        Assert.Single(rig.Outputs(), output => output is not null);
    }

    [Fact]
    public void OutputOverriddenOnAPrefabInstance_InAClosedScene_IsCounted()
    {
        using var rig = new AudioMixerRig();
        var context = rig.Context;
        context.Add("Box", null, AudioMixerRig.Source(rig.Mixer, B));
        var prefab = context.Creator.CreateFromEntity(context.Entity("Box"), "Assets")!.Value.Guid.ToString();
        context.Scene.DestroyEntity(context.Entity("Box").Id);
        // Prefab のファイルは B のまま。A を指すのは、インスタンスの上書きだけ。
        for (var index = 0; index < 2; index++)
        {
            var instance = context.Place(prefab, null);
            context.Undo.Execute(SetFieldsCommand.Create(
                context.Scene, instance, "AudioSource", ("output", new JsonObject { ["guid"] = rig.Mixer.ToString(), ["fileID"] = A })));
        }
        var text = SceneYaml.Write(context.Scene, PrefabTestContext.Schema);
        Assert.Contains("propertyPath: m_Output", text);
        Assert.DoesNotContain("m_Output: {", text);
        context.Files.Write("Assets/Closed.scene", text);
        context.Scene.ReplaceAll([]);

        Assert.Equal(new AudioMixerUsageCount(0, 2), rig.Usage.Count(rig.Mixer, new HashSet<long> { A }));
        Assert.True(rig.Model.RemoveGroup(A));

        Assert.Equal([("A", 0, 2)], rig.Prompt.Calls);
    }

    [Theory]
    [InlineData(2)]
    [InlineData(0)]
    public void DeletingAGroup_WithAnUnreadableFile_IsRefused(int openSources)
    {
        using var rig = new AudioMixerRig();
        for (var index = 0; index < openSources; index++)
        {
            rig.AddSource($"Open{index}", A);
        }
        var locked = rig.WriteClosedFile("Assets/Locked.scene", A, 1);
        var before = rig.Text;

        using (new FileStream(locked, FileMode.Open, FileAccess.Read, FileShare.None))
        {
            Assert.False(rig.Model.RemoveGroup(A));
        }

        Assert.Empty(rig.Prompt.Calls);
        Assert.Equal(before, rig.Text);
        Assert.Equal(0, rig.Undo.UndoCount);
        Assert.Equal(openSources, rig.Outputs().Count(output => output is not null));
        Assert.Contains("Assets/Locked.scene", Assert.Single(rig.Context.Files.Warnings).Message);

        // ファイルを放したあとは、数えて確かめる。
        Assert.True(rig.Model.RemoveGroup(A));
        Assert.Equal([("A", openSources, 1)], rig.Prompt.Calls);
    }

    // エディタで足したグループの fileID は 64 bit 全域の値。double を通すと 2^53 を超える値が別の値になる。
    private const long Wide = 1234567890123456789;

    [Fact]
    public void GroupWithAFileIdAbove2Pow53_IsCounted_AndItsOutputIsCleared()
    {
        using var rig = new AudioMixerRig();
        rig.AddSource("Wide", Wide);
        // double に丸めたときに Wide と同じ値になる隣の fileID。別のグループなので、数えない。
        rig.AddSource("Neighbor", Wide - 21);
        rig.SaveScene("Assets/Open.scene");
        var closed = rig.WriteClosedFile("Assets/Closed.scene", Wide, 2);
        var groups = new HashSet<long> { Wide };

        Assert.Contains(string.Create(CultureInfo.InvariantCulture, $"m_Output: {{fileID: {Wide}, guid: {rig.Mixer}"), File.ReadAllText(closed));
        Assert.Equal(new AudioMixerUsageCount(1, 2), rig.Usage.Count(rig.Mixer, groups));

        foreach (var command in rig.Usage.ClearOpenOutputs(rig.Mixer, groups))
        {
            rig.Undo.Execute(command);
        }

        Assert.Equal(new AudioMixerUsageCount(0, 2), rig.Usage.Count(rig.Mixer, groups));
        Assert.Equal(Wide - 21, rig.Outputs().Single(output => output is not null)!["fileID"]!.GetValue<long>());
    }

    [Fact]
    public void OutputOverriddenOnAPrefabInstance_KeepsAFileIdAbove2Pow53()
    {
        using var rig = new AudioMixerRig();
        var context = rig.Context;
        context.Add("Box", null, AudioMixerRig.Source(rig.Mixer, B));
        var prefab = context.Creator.CreateFromEntity(context.Entity("Box"), "Assets")!.Value.Guid.ToString();
        context.Scene.DestroyEntity(context.Entity("Box").Id);
        var instance = context.Place(prefab, null);
        context.Undo.Execute(SetFieldsCommand.Create(
            context.Scene, instance, "AudioSource", ("output", new JsonObject { ["guid"] = rig.Mixer.ToString(), ["fileID"] = Wide })));

        var text = SceneYaml.Write(context.Scene, PrefabTestContext.Schema);
        context.Files.Write("Assets/Closed.scene", text);
        context.Scene.ReplaceAll([]);

        Assert.Contains("propertyPath: m_Output", text);
        Assert.Contains(string.Create(CultureInfo.InvariantCulture, $"objectReference: {{fileID: {Wide}, guid: {rig.Mixer}"), text);
        Assert.Equal(new AudioMixerUsageCount(0, 1), rig.Usage.Count(rig.Mixer, new HashSet<long> { Wide }));
    }
}

using System.Text.Json.Nodes;
using System.Numerics;
using SDEngine.Editor.Core.Data;
using SDEngine.Editor.Core.Protocol;
using SDEngine.Editor.Core.Connection;
using SDEngine.Editor.Core.Scene;
using SDEngine.Editor.Core.SceneView;
using SDEngine.Editor.Core.Sync;
using SDEngine.Editor.Core.Undo;
using SDEngine.Editor.Tests.Fakes;
using Xunit;

namespace SDEngine.Editor.Tests.Hierarchy;

// FR-TOON-06 受け入れ条件: ボーンの回転ギズモ 1 ドラッグ = 1 Undo。Undo で戻り、ランタイムへ戻しが出る。
public sealed class BonePoseUndoTests
{
    [Fact]
    public void RotatingABoneWithTheGizmoIsOneUndoAndSendsTheRestoredValue()
    {
        var document = new SceneDocument();
        new SceneSerializer(SampleScenes.LoadSchema())
            .Load(Path.Combine(RepoFile.Root, "Tests", "Scenes", "test_skinning_pose.scene"), document);
        var bone = document.Entities().First(e => new EntityInfoView(e.FindComponent("EntityInfo")!).Name == "J_Bip_L_UpperArm");
        TransformView View() => new(document.Find(bone.Id)!.FindComponent("Transform")!);
        var before = View().LocalRotation;
        var position = View().LocalPosition;
        var scale = View().LocalScale;

        var stack = new UndoStack();
        var channel = new FakeRuntimeChannel(connected: true);
        // Undo の戻しは、同期の窓口（SyncSession）が文書の変更から SetFields を送る。
        using var sync = new SyncSession(channel, document, SampleScenes.LoadSchema());
        sync.StartConnectSync();
        channel.RaiseMessage(Envelope.Create(EnvelopeKind.Event, SyncApplied.MessageType, new SyncApplied { Epoch = 1 }));
        using var edits = new EditCommandBuilder(document, sync);
        var session = new GizmoSession(document, stack, sync);
        GizmoEntityState State(Quaternion rotation) => new()
        {
            Guid = bone.Id.ToString(),
            LocalPosition = ViewCameraState.WriteVector3(position),
            LocalRotation = ViewCameraState.WriteQuaternion(rotation),
            LocalScale = ViewCameraState.WriteVector3(scale),
        };

        session.OnBegin(new GizmoBegin { Session = 1, Tool = GizmoTool.Rotate, Space = GizmoSpace.Local, Entities = [State(before)] });
        Quaternion rotated = before;
        for (var i = 1; i <= 5; ++i)
        {
            rotated = Quaternion.Normalize(Quaternion.CreateFromAxisAngle(Vector3.UnitX, 0.1f * i) * before);
            session.OnUpdate(new GizmoUpdate { Session = 1, Entities = [State(rotated)] });
        }
        session.OnEnd(new GizmoEnd { Session = 1, Entities = [State(rotated)] });

        Assert.Equal(1, stack.UndoCount);
        Assert.NotEqual(before, View().LocalRotation);

        var sentBefore = channel.Sent<SetFields>().Count;
        stack.Undo();
        Assert.Equal(before, View().LocalRotation);
        Assert.Equal(sentBefore + 1, channel.Sent<SetFields>().Count);
        var sent = channel.Sent<SetFields>()[^1];
        Assert.True(JsonNode.DeepEquals(ViewCameraState.WriteQuaternion(before), sent.Fields!["localRotation"]));
    }
}

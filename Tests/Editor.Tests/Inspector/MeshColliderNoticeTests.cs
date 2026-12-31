using System.ComponentModel;
using System.Text.Json.Nodes;
using SDEngine.Editor.Core.Data;
using SDEngine.Editor.Core.Inspector;
using SDEngine.Editor.Core.Undo;
using Xunit;

namespace SDEngine.Editor.Tests;

// Mesh Collider を使えない組の、Inspector の警告。条件は、ランタイムが Console に書く理由と同じ。
public class MeshColliderNoticeTests
{
    private const string Collider = "MeshCollider";
    private const string Rigidbody = "Rigidbody";
    private const string Transform = TransformView.TypeName;
    private const string OnDynamic = "Convex がオフの Mesh Collider は、Is Kinematic がオフの Rigidbody に使えない";
    private const string Trigger = "Convex がオフの Mesh Collider は、Trigger にできない";
    private static readonly Core.Schema.SchemaDocument Schema = SampleScenes.LoadSchema();

    private static ComponentData Make(string typeName, params (string Field, JsonNode? Value)[] values)
    {
        var data = ComponentData.CreateDefault(Schema, typeName);
        foreach (var (field, value) in values)
        {
            data.Set(field, value);
        }
        return data;
    }

    private static ComponentData Body(bool isKinematic = false, double mass = 1)
    {
        return Make(Rigidbody, ("isKinematic", JsonValue.Create(isKinematic)), ("mass", JsonValue.Create(mass)));
    }

    private static ComponentData Mesh(bool convex = false, bool isTrigger = false, bool enabled = true)
    {
        return Make(Collider, ("convex", JsonValue.Create(convex)), ("isTrigger", JsonValue.Create(isTrigger)), ("enabled", JsonValue.Create(enabled)));
    }

    private static EntityData Add(SceneDocument scene, EntityId? parent, params ComponentData[] components)
    {
        return scene.CreateEntity(EntityId.NewId(), parent, int.MaxValue, [Make(Transform), .. components]);
    }

    private static int Count(INotifyPropertyChanged source, string property, Action action)
    {
        var count = 0;
        void Handler(object? sender, PropertyChangedEventArgs e)
        {
            if (e.PropertyName == property)
            {
                count++;
            }
        }
        source.PropertyChanged += Handler;
        action();
        source.PropertyChanged -= Handler;
        return count;
    }

    [Fact]
    public void NoticeDisappearsWhenThePairIsFixed()
    {
        var scene = new SceneDocument();
        var undo = new UndoStack();
        var kinematicParent = Add(scene, null, Body(isKinematic: true));
        var entity = Add(scene, null, Mesh(), Body());
        var context = new ComponentEditContext(scene, entity.Id, undo, null);
        using var inspector = InspectorViewModelBuilder.Build(Schema, scene.Find(entity.Id)!.FindComponent(Collider)!, context);
        Assert.Equal(OnDynamic, inspector.Notice);

        // 文が変わる操作は 1 回だけ知らせる。変わらない操作は知らせない。
        void Step(Action action, string? expected)
        {
            var before = inspector.Notice;
            var notified = Count(inspector, nameof(ComponentInspectorViewModel.Notice), action);
            Assert.Equal(expected ?? before, inspector.Notice);
            Assert.Equal(expected is null ? 0 : 1, notified);
        }

        void Set(EntityId id, string typeName, string field, JsonNode? value)
        {
            undo.Execute(SetFieldsCommand.Create(scene, id, typeName, (field, value)));
        }

        // Convex。
        Step(() => Set(entity.Id, Collider, "convex", JsonValue.Create(true)), "");
        Step(undo.Undo, OnDynamic);
        // Is Kinematic。
        Step(() => Set(entity.Id, Rigidbody, "isKinematic", JsonValue.Create(true)), "");
        Step(undo.Undo, OnDynamic);
        // 無効。
        Step(() => Set(entity.Id, Collider, "enabled", JsonValue.Create(false)), "");
        Step(undo.Undo, OnDynamic);
        // 文に関係しない値。
        Step(() => Set(entity.Id, Rigidbody, "linearDamping", JsonValue.Create(0.5)), null);
        // Rigidbody の削除と、足し直し。
        var body = scene.Find(entity.Id)!.FindComponent(Rigidbody)!.Clone();
        Step(() => scene.RemoveComponent(entity.Id, Rigidbody), "");
        Step(() => scene.AddComponent(entity.Id, body), OnDynamic);
        Step(() => scene.RemoveComponent(entity.Id, Rigidbody), "");
        // 親の付け替え。Rigidbody の無い Collider は、祖先の Rigidbody の体に入る。
        var dynamicParent = Add(scene, null, Body());
        Step(() => undo.Execute(new ReparentCommand(scene, entity.Id, dynamicParent.Id, 0)), OnDynamic);
        Step(undo.Undo, "");
        Step(undo.Redo, OnDynamic);
        Step(() => undo.Execute(new ReparentCommand(scene, entity.Id, kinematicParent.Id, 0)), "");
        // 祖先の値。
        Step(() => Set(kinematicParent.Id, Rigidbody, "isKinematic", JsonValue.Create(false)), OnDynamic);
        Step(undo.Undo, "");
        // Trigger。
        Step(() => Set(entity.Id, Collider, "isTrigger", JsonValue.Create(true)), Trigger);
        Step(undo.Undo, "");
    }

    [Fact]
    public void NoticeFollowsTheRuleTable()
    {
        static string Find(Func<SceneDocument, EntityData> build)
        {
            var scene = new SceneDocument();
            return MeshColliderNotice.Find(scene, build(scene).Id);
        }

        // Convex がオンなら、どの組も使える。
        Assert.Equal("", Find(scene => Add(scene, null, Mesh(convex: true), Body())));
        Assert.Equal("", Find(scene => Add(scene, null, Mesh(convex: true, isTrigger: true))));
        Assert.Equal("", Find(scene => Add(scene, Add(scene, null, Body()).Id, Mesh(convex: true))));
        // Convex がオフ。
        Assert.Equal("", Find(scene => Add(scene, null, Mesh())));
        Assert.Equal("", Find(scene => Add(scene, null, Mesh(), Body(isKinematic: true))));
        Assert.Equal(OnDynamic, Find(scene => Add(scene, null, Mesh(), Body())));
        Assert.Equal(OnDynamic, Find(scene => Add(scene, Add(scene, null, Body()).Id, Mesh())));
        Assert.Equal("", Find(scene => Add(scene, Add(scene, null, Body(isKinematic: true)).Id, Mesh())));
        // Trigger の判定が先。
        Assert.Equal(Trigger, Find(scene => Add(scene, null, Mesh(isTrigger: true))));
        Assert.Equal(Trigger, Find(scene => Add(scene, null, Mesh(isTrigger: true), Body())));
        Assert.Equal(Trigger, Find(scene => Add(scene, null, Mesh(isTrigger: true), Body(isKinematic: true))));
        // 無効な Collider は調べない。
        Assert.Equal("", Find(scene => Add(scene, null, Mesh(enabled: false), Body())));
        Assert.Equal("", Find(scene => Add(scene, null, Mesh(isTrigger: true, enabled: false))));
        // いちばん近い Rigidbody が決める。
        Assert.Equal("", Find(scene => Add(scene, Add(scene, null, Body()).Id, Mesh(), Body(isKinematic: true))));
        Assert.Equal(OnDynamic, Find(scene => Add(scene, Add(scene, null, Body(isKinematic: true)).Id, Mesh(), Body())));
        // 質量 0 の Rigidbody は飛ばして、その上の祖先を見る。
        Assert.Equal("", Find(scene => Add(scene, null, Mesh(), Body(mass: 0))));
        Assert.Equal("", Find(scene => Add(scene, Add(scene, null, Body(isKinematic: true)).Id, Mesh(), Body(mass: 0))));
        Assert.Equal(OnDynamic, Find(scene => Add(scene, Add(scene, null, Body()).Id, Mesh(), Body(isKinematic: true, mass: 0))));
        // 拡大 0 の親の下の Rigidbody も飛ばす。
        Assert.Equal("", Find(scene =>
        {
            var parent = Add(scene, null);
            scene.SetFields(parent.Id, Transform, [("localScale", JsonVectors.Write(0f, 1f, 1f))]);
            return Add(scene, parent.Id, Mesh(), Body());
        }));
        // Mesh Collider の無いエンティティ。
        Assert.Equal("", Find(scene => Add(scene, null, Body())));
    }
}

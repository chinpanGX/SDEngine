using System.Numerics;
using System.Text.Json.Nodes;
using SDEngine.Editor.Core.Assets;
using SDEngine.Editor.Core.Data;
using SDEngine.Editor.Core.Inspector;
using SDEngine.Editor.Core.Mathematics;
using SDEngine.Editor.Core.Scene;
using SDEngine.Editor.Core.Undo;
using SDEngine.Editor.Tests.PrefabFiles;
using Xunit;

namespace SDEngine.Editor.Tests.Cli;

// コンポーネントとフィールドの操作（add-component、remove-component、set-field）。
// CLI が書いたシーンと、同じ操作を Undo のコマンドで行って保存したシーンを、バイト列で比べる。
public sealed class CliComponentTests
{
    private static string Scene(string name) => Path.Combine(RepoFile.Root, "Tests", "Scenes", name);

    // inspector_lights.scene の Point Light（Transform と Light を持つ）。
    private const string PointLightId = "a1a1a1a1a1a1a1a1a1a1a1a1a1a1a111";

    // inspector_basic.scene の Cube（MeshFilter を持つ）。
    private const string CubeId = "a1a1a1a1a1a1a1a1a1a1a1a1a1a1a103";

    private static EntityId Id(string text) => EntityId.TryParse(text, out var id) ? id : throw new ArgumentException(text);

    private static string CopySource(CliTestHost host, string source)
    {
        var path = host.PathOf("a.scene");
        File.Copy(source, path);
        return path;
    }

    // database は、スクリプトのコンポーネント（.h の GUID で指す）のあるシーンでだけ渡す。
    private static SceneDocument Load(string path, AssetDatabase? database = null)
    {
        var scene = new SceneDocument();
        new SceneSerializer(PrefabTestContext.Schema, database: database).Load(path, scene);
        return scene;
    }

    // 元のシーンを読み、同じ操作をコマンドで行って保存したファイルのパスを返す。
    private static string Expected(
        CliTestHost host, string source, Func<SceneDocument, IUndoableCommand> command, AssetDatabase? database = null)
    {
        var scene = Load(source, database);
        new UndoStack().Execute(command(scene));
        var path = host.PathOf("expected.scene");
        new SceneSerializer(PrefabTestContext.Schema, database: database).Save(scene, path);
        return path;
    }

    private static EntityData WithComponent(SceneDocument scene, string typeName)
    {
        return scene.Entities().Single(entity => entity.FindComponent(typeName) is not null);
    }

    [Fact]
    public void AddComponentMatchesCommand()
    {
        using var host = new CliTestHost();
        var source = Scene("inspector_lights.scene");
        var path = CopySource(host, source);
        var result = host.Run("add-component", path, PointLightId, "Camera");
        Assert.True(result.ExitCode == 0, result.Error);
        var expected = Expected(host, source, scene => new AddComponentCommand(scene, Id(PointLightId), PrefabTestContext.Schema, "Camera"));
        Assert.Equal(CliTestHost.NormalizeIds(File.ReadAllText(expected)), CliTestHost.NormalizeIds(File.ReadAllText(path)));
    }

    [Fact]
    public void AddComponentAddsTheRendererWithTheParticleSystem()
    {
        using var host = new CliTestHost();
        var path = CopySource(host, Scene("inspector_lights.scene"));

        var first = host.Run("add-component", path, PointLightId, "ParticleSystem");
        Assert.True(first.ExitCode == 0, first.Error);
        var entity = Load(path).Find(Id(PointLightId))!;
        Assert.NotNull(entity.FindComponent("ParticleSystem"));
        Assert.NotNull(entity.FindComponent("ParticleSystemRenderer"));

        // Inspector の Add Component と同じ動き。一緒に付いた Renderer は、もう足せない。
        var saved = File.ReadAllText(path);
        var second = host.Run("add-component", path, PointLightId, "ParticleSystemRenderer");
        Assert.NotEqual(0, second.ExitCode);
        Assert.Contains("すでにある", second.Error);
        Assert.Equal(saved, File.ReadAllText(path));
    }

    [Fact]
    public void RemoveComponentMatchesCommand()
    {
        using var host = new CliTestHost();
        var source = Scene("inspector_lights.scene");
        var path = CopySource(host, source);
        var result = host.Run("remove-component", path, PointLightId, "Light");
        Assert.True(result.ExitCode == 0, result.Error);
        CliTestHost.AssertSameBytes(Expected(host, source, scene => new RemoveComponentCommand(scene, Id(PointLightId), "Light")), path);
    }

    [Theory]
    [InlineData("inspector_lights.scene", PointLightId, "Light.intensity", "2.5")]
    [InlineData("inspector_lights.scene", PointLightId, "Transform.localPosition", "[1,2,3]")]
    [InlineData("inspector_lights.scene", PointLightId, "Transform.localPosition.1", "4")]
    [InlineData("inspector_lights.scene", PointLightId, "Light.enabled", "false")]
    [InlineData("inspector_lights.scene", PointLightId, "EntityInfo.name", "\"Lamp\"")]
    [InlineData("inspector_basic.scene", CubeId, "MeshFilter.mesh", """{"guid":"5d3e0000000000000000000000000001","fileID":10303}""")]
    public void SetFieldMatchesSetFieldsCommand(string sceneName, string entity, string field, string value)
    {
        using var host = new CliTestHost();
        var source = Scene(sceneName);
        var path = CopySource(host, source);
        var before = CliTestHost.Hash(path);
        var result = host.Run("set-field", path, entity, field, value);
        Assert.True(result.ExitCode == 0, result.Error);
        Assert.NotEqual(before, CliTestHost.Hash(path));
        var dot = field.IndexOf('.', StringComparison.Ordinal);
        var expected = Expected(host, source,
            scene => SetFieldsCommand.Create(scene, Id(entity), field[..dot], (field[(dot + 1)..], JsonNode.Parse(value))));
        CliTestHost.AssertSameBytes(expected, path);
    }

    [Fact]
    public void EulerAnglesWritesRotation()
    {
        using var host = new CliTestHost();
        var source = Scene("inspector_lights.scene");
        var path = CopySource(host, source);
        var result = host.Run("set-field", path, PointLightId, "Transform.localEulerAngles", "[10,90,0]");
        Assert.True(result.ExitCode == 0, result.Error);
        var rotation = EulerAngles.ToQuaternion(new Vector3(10, 90, 0));
        var expected = Expected(host, source, scene => SetFieldsCommand.Create(scene, Id(PointLightId), TransformView.TypeName,
            ("localRotation", new JsonArray([.. new[] { rotation.X, rotation.Y, rotation.Z, rotation.W }.Select(v => (JsonNode)JsonValue.Create((double)v))]))));
        CliTestHost.AssertSameBytes(expected, path);
    }

    [Fact]
    public void TimeOfDayMovesSun()
    {
        using var host = new CliTestHost();
        // Time Of Day はスクリプトの型なので、CLI はプロジェクトのスクリプトの型情報から読む。
        SampleScenes.WriteTimeOfDayScriptSchema(host.Root);
        var database = new AssetDatabase(host.Root);
        database.Refresh();
        var source = Scene("time_of_day_basic.scene");
        var path = CopySource(host, source);
        var original = Load(source, database);
        var clock = WithComponent(original, TimeOfDaySunEdit.TypeName).Id;
        var sun = WithComponent(original, "Light").Id;
        var result = host.Run("set-field", path, clock.ToString(), "TimeOfDay.time", "0.25");
        Assert.True(result.ExitCode == 0, result.Error);

        var expected = Expected(host, source, scene =>
        {
            var value = JsonNode.Parse("0.25");
            var set = SetFieldsCommand.Create(scene, clock, TimeOfDaySunEdit.TypeName, ("time", value));
            return TimeOfDaySunEdit.Wrap(scene, clock, "time", value, set);
        }, database);
        CliTestHost.AssertSameBytes(expected, path);
        var rotationBefore = new TransformView(original.Find(sun)!.FindComponent(TransformView.TypeName)!).LocalRotation;
        var rotationAfter = new TransformView(Load(path, database).Find(sun)!.FindComponent(TransformView.TypeName)!).LocalRotation;
        Assert.NotEqual(rotationBefore, rotationAfter);
    }

    [Fact]
    public void PrefabInstanceRecordsOverride()
    {
        using var context = PrefabTestContext.WithInstance("Car", "Body");
        var path = context.Files.Full("Assets/p.scene");
        var serializer = new SceneSerializer(PrefabTestContext.Schema);
        serializer.Save(context.Scene, path);

        var expectedScene = new SceneDocument();
        serializer.Load(path, expectedScene, context.Files.Database);
        var car = expectedScene.Entities().Single(entity => entity.PrefabLink is not null && PrefabTestContext.NameOf(entity) == "Car");
        var overridesBefore = car.PrefabLink!.Instance.Modifications.Count;
        new UndoStack().Execute(SetFieldsCommand.Create(expectedScene, car.Id, TransformView.TypeName, ("localPosition", JsonNode.Parse("[1,2,3]"))));
        Assert.True(car.PrefabLink.Instance.Modifications.Count > overridesBefore);
        var expectedPath = context.Files.Full("Assets/expected.scene");
        serializer.Save(expectedScene, expectedPath);

        using var output = new StringWriter();
        using var error = new StringWriter();
        var code = SDEngine.Editor.Cli.CliApp.Run(
            ["set-field", path, car.Id.ToString(), "Transform.localPosition", "[1,2,3]", "--project", context.Files.Root], output, error);
        Assert.True(code == 0, error.ToString());
        CliTestHost.AssertSameBytes(expectedPath, path);

        var written = new SceneDocument();
        serializer.Load(path, written, context.Files.Database);
        Assert.True(written.Find(car.Id)!.PrefabLink!.Instance.Modifications.Count > overridesBefore);
    }

    [Theory]
    [InlineData("set-field", "Nope.value", "1")]
    [InlineData("set-field", "Light.nope", "1")]
    [InlineData("set-field", "Light.intensity", "\"bright\"")]
    [InlineData("set-field", "Light.enabled", "1")]
    [InlineData("set-field", "Transform.localPosition", "[1,2]")]
    [InlineData("set-field", "Transform.localPosition.5", "1")]
    [InlineData("set-field", "Transform.localPosition.x", "1")]
    [InlineData("set-field", "Transform.localEulerAngles", "[1,2]")]
    [InlineData("set-field", "Camera.fieldOfView", "60")]
    [InlineData("set-field", "Light.intensity", "{bad json")]
    [InlineData("set-field", "intensity", "1")]
    [InlineData("add-component", "Light", null)]
    [InlineData("add-component", "Nope", null)]
    [InlineData("add-component", "EntityInfo", null)]
    [InlineData("remove-component", "Transform", null)]
    [InlineData("remove-component", "EntityInfo", null)]
    [InlineData("remove-component", "Camera", null)]
    public void BadTypeFieldValueReturnOne(string verb, string target, string? value)
    {
        using var host = new CliTestHost();
        var path = CopySource(host, Scene("inspector_lights.scene"));
        var before = CliTestHost.Hash(path);
        var result = value is null ? host.Run(verb, path, PointLightId, target) : host.Run(verb, path, PointLightId, target, value);
        Assert.Equal(1, result.ExitCode);
        Assert.NotEqual("", result.Error);
        Assert.Equal(before, CliTestHost.Hash(path));
    }
}

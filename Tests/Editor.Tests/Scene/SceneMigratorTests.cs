using SDEngine.Editor.Core.Data;
using SDEngine.Editor.Core.Scene;
using Xunit;

namespace SDEngine.Editor.Tests.SceneFiles;

// FR-EDT-09 受け入れ条件 3、4: 移行（読み込み → 移行 → 保存の結果が、期待のファイルと完全一致する）。
// 最初の版には実際の型の段が無いので、仕組みは、テスト用の型 TestLamp の古い版（serializedVersion 0 → 1）で確かめる。
public sealed class SceneMigratorTests
{
    private const string V0Sample = "Tests/Data/Scene/Migration/lamp_v0.scene";
    // 期待のファイル: TestLamp が現行の版（1）の、同じシーン。
    private const string V1Expected = "Tests/Scenes/ecs06_three_levels.scene";

    private readonly Core.Schema.SchemaDocument _schema = SampleScenes.LoadSchema();

    // テスト用の古い版（0）の TestLamp は、強さが m_Brightness で、m_Count が無かった。
    private static SceneMigrator TestLampMigrator()
    {
        return new SceneMigrator([
            new SceneMigrationStep("TestLamp", 0, document =>
            {
                document.Rename("m_Brightness", "m_Intensity");
                if (!document.Has("m_Count"))
                {
                    document.SetScalar("m_Count", "3");
                }
            }),
        ]);
    }

    [Fact]
    public void OldVersionSample_IsMigratedAndSaved_ToTheExpectedFileExactly()
    {
        var folder = Path.Combine(Path.GetTempPath(), "sdengine-migrate-" + System.Guid.NewGuid().ToString("N"));
        Directory.CreateDirectory(folder);
        try
        {
            var path = Path.Combine(folder, "lamp_v0.scene");
            File.Copy(Path.Combine(RepoFile.Root, V0Sample), path);
            var serializer = new SceneSerializer(_schema, TestLampMigrator());

            var scene = new SceneDocument();
            var result = serializer.Load(path, scene);
            var saved = Path.Combine(folder, "saved.scene");
            serializer.Save(scene, saved);

            Assert.True(result.Migrated);
            Assert.Equal(RepoFile.Read(V1Expected), File.ReadAllText(saved));
        }
        finally
        {
            Directory.Delete(folder, recursive: true);
        }
    }

    [Fact]
    public void MigratedScene_IsUnsaved_SoThatSavingRewritesTheFileToTheCurrentVersion()
    {
        var path = Path.Combine(RepoFile.Root, V0Sample);
        var scene = new SceneDocument();

        new SceneSerializer(_schema, TestLampMigrator()).Load(path, scene);

        Assert.True(scene.IsDirty);
        var lamp = scene.Entities().Select(entity => entity.FindComponent("TestLamp")).First(component => component is not null)!;
        Assert.Equal(2.5, lamp.Get("intensity")!.GetValue<double>());
    }

    [Fact]
    public void CurrentVersionFile_IsReturnedUnchanged()
    {
        var yaml = RepoFile.Read(V1Expected);

        var migrated = TestLampMigrator().Migrate(yaml, _schema, out var changed);

        Assert.False(changed);
        Assert.Same(yaml, migrated);
    }

    [Fact]
    public void OldVersionWithoutAStep_IsAnErrorThatNamesTheTypeAndTheVersions()
    {
        var yaml = RepoFile.Read(V0Sample);

        var error = Assert.Throws<SceneMigrationException>(() => new SceneMigrator().Migrate(yaml, _schema, out _));

        Assert.Contains("TestLamp", error.Message);
        Assert.Contains("0", error.Message);
        Assert.True(error.Line > 0);
    }

    [Fact]
    public void NewerVersionThanTheEditorKnows_IsAnError()
    {
        var yaml = RepoFile.Read(V1Expected).Replace("Transform:\n  serializedVersion: 1", "Transform:\n  serializedVersion: 2");

        var error = Assert.Throws<SceneMigrationException>(() => TestLampMigrator().Migrate(yaml, _schema, out _));

        Assert.Contains("新しい", error.Message);
    }

    [Fact]
    public void StepsMigrateOneVersionAtATime_InOrder()
    {
        var order = new List<int>();
        var schemaJson = System.Text.Json.Nodes.JsonNode.Parse(RepoFile.Read("Editor/Editor.Core/Protocol/schema.json"))!.AsObject();
        // Transform を version 3 にした型情報で、0 → 1 → 2 → 3 の 3 段が順に呼ばれる。
        schemaJson["components"]!.AsArray().First(c => c!["type"]!.GetValue<string>() == "Transform")!["serializedVersion"] = 3;
        var schema = Core.Schema.SchemaDocument.Parse(schemaJson.ToJsonString());
        var migrator = new SceneMigrator([
            new SceneMigrationStep("Transform", 0, _ => order.Add(0)),
            new SceneMigrationStep("Transform", 1, _ => order.Add(1)),
            new SceneMigrationStep("Transform", 2, _ => order.Add(2)),
        ]);
        var yaml = "%YAML 1.1\n%TAG !u! tag:unity3d.com,2011:\n"
            + "--- !u!4 &5\nTransform:\n  serializedVersion: 0\n  m_GameObject: {fileID: 1}\n  m_Father: {fileID: 0}\n";

        var result = migrator.Migrate(yaml, schema, out var changed);

        Assert.True(changed);
        Assert.Equal([0, 1, 2], order);
        Assert.Contains("serializedVersion: 3", result);
    }

    [Fact]
    public void TwoStepsForTheSameTypeAndVersion_AreRejected()
    {
        Assert.Throws<ArgumentException>(() => new SceneMigrator([
            new SceneMigrationStep("TestLamp", 0, _ => { }),
            new SceneMigrationStep("TestLamp", 0, _ => { }),
        ]));
    }

    [Fact]
    public void TypesTheSchemaDoesNotKnow_AreLeftAlone()
    {
        var yaml = "%YAML 1.1\n%TAG !u! tag:unity3d.com,2011:\n--- !u!64 &9\nMeshCollider:\n  serializedVersion: 2\n  m_GameObject: {fileID: 1}\n";

        var result = new SceneMigrator().Migrate(yaml, _schema, out var changed);

        Assert.False(changed);
        Assert.Same(yaml, result);
    }
}

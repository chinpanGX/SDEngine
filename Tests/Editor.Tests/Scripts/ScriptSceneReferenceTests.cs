using System.Text.Json.Nodes;
using SDEngine.Editor.Core.Assets;
using SDEngine.Editor.Core.Data;
using SDEngine.Editor.Core.Prefab;
using SDEngine.Editor.Core.Scene;
using SDEngine.Editor.Core.Schema;
using SDEngine.Editor.Core.Scripts;
using SDEngine.Editor.Core.Undo;
using SDEngine.Editor.Tests.SceneFiles;
using Xunit;

namespace SDEngine.Editor.Tests.Scripts;

// スクリプトのコンポーネントを、シーンと Prefab が .h の GUID（m_Script）で指す。型の名前と .h の名前が合わないプロジェクトは、ビルドエラー。
public sealed class ScriptSceneReferenceTests : IDisposable
{
    private const string HeaderPath = "Assets/Scripts/Health.h";

    private static readonly string s_builtinPath = Path.Combine(RepoFile.Root, "Editor", "Editor.Core", "Protocol", "schema.json");
    private static readonly EntityId s_id = EntityId.Parse("aa" + new string('b', 28) + "01");

    private readonly AssetProject _project = new();
    private readonly SchemaDocument _schema;
    private readonly AssetGuid _headerGuid;

    public ScriptSceneReferenceTests()
    {
        ScriptSchemaSample.WriteTo(_project.Root);
        _schema = SchemaDocument.Load(s_builtinPath, _project.Root);
        _project.Write(HeaderPath, "struct Health {};\n");
        _project.Database.Refresh();
        Assert.True(_project.Database.TryGetGuid(HeaderPath, out _headerGuid));
    }

    public void Dispose()
    {
        _project.Dispose();
    }

    private string ScriptLine => $"  m_Script: {{fileID: 11500000, guid: {_headerGuid}, type: 3}}\n";

    /// <summary>スクリプトのコンポーネント（Health。値は既定値と違う）と、組み込みの 114（Volume）を持つエンティティ。</summary>
    private EntityData Entity()
    {
        var health = ComponentData.CreateDefault(_schema, ScriptSchemaSample.TypeName);
        health.Set("value", JsonValue.Create(42.5));
        return new EntityData(
            s_id,
            null,
            [
                SceneFileFixtures.Info(_schema, "Player"), SceneFileFixtures.Transform(_schema, 1), health,
                ComponentData.CreateDefault(_schema, "Volume"),
            ]);
    }

    private static SceneDocument ToScene(IEnumerable<EntityData> entities)
    {
        var scene = new SceneDocument();
        scene.ReplaceAll(entities);
        return scene;
    }

    [Fact]
    public void A_saved_scene_points_at_the_script_by_the_guid_of_its_header_and_reads_back_the_same()
    {
        var serializer = new SceneSerializer(_schema, database: _project.Database);
        var scene = ToScene([Entity()]);
        var path = _project.Full("Assets/Main.scene");

        serializer.Save(scene, path);
        var text = File.ReadAllText(path);
        var read = new SceneDocument();
        serializer.Load(path, read, _project.Database);

        Assert.Contains(ScriptLine, text);
        Assert.DoesNotContain("m_TypeName: \"Health\"", text);
        Assert.Contains("m_TypeName: \"Volume\"", text);   // 組み込みは、型の名前のまま
        SceneFileFixtures.AssertSameData(scene, read);
        Assert.Equal("42.5", read.Find(s_id)!.FindComponent(ScriptSchemaSample.TypeName)!.Get("value")!.ToJsonString());
        Assert.Equal(text, serializer.Serialize(read));
    }

    [Fact]
    public void A_prefab_points_at_the_script_by_the_guid_of_its_header_and_reads_back_the_same()
    {
        var prefab = new PrefabAsset([Entity()]);

        var text = PrefabSerializer.Write(prefab, _schema, _project.Database);
        var read = PrefabSerializer.Read(text, _schema, database: _project.Database);

        Assert.Contains(ScriptLine, text);
        Assert.DoesNotContain("m_TypeName: \"Health\"", text);
        SceneFileFixtures.AssertSameData(ToScene(prefab.Entities), ToScene(read.Entities));
        Assert.Equal(text, PrefabSerializer.Write(read, _schema, _project.Database));
    }

    [Fact]
    public void A_prefab_created_from_an_entity_points_at_the_script_by_the_guid_of_its_header()
    {
        var scene = ToScene([Entity()]);
        var creator = new PrefabCreator(scene, new UndoStack(), _project.Database, _schema);

        var created = creator.CreateFromEntity(scene.Find(s_id)!, "Assets/Prefabs");

        Assert.NotNull(created);
        var text = File.ReadAllText(_project.Full(created.Value.Path));
        Assert.Contains(ScriptLine, text);
        Assert.DoesNotContain("m_TypeName: \"Health\"", text);
    }

    [Fact]
    public void Without_the_guid_table_a_script_is_written_by_its_type_name()
    {
        // ランタイムへ送る文字列は、ランタイムが書く形（型の名前）と同じでなければならない。
        var text = SceneYaml.Write(ToScene([Entity()]), _schema);

        Assert.Contains("m_TypeName: \"Health\"", text);
        Assert.DoesNotContain("m_Script", text);
    }

    [Fact]
    public void A_script_whose_header_is_not_in_the_guid_table_keeps_its_reference_when_saved_again()
    {
        var text = SceneYaml.Write(ToScene([Entity()]), _schema, ScriptTypeMap.From(_project.Database));

        // .h を消したあとのプロジェクト（表から GUID を引けない）で読んで、書き直す。
        var rewritten = SceneYaml.Write(ToScene(SceneYaml.Read(text, _schema)), _schema);

        Assert.Contains(ScriptLine, rewritten);
        Assert.Contains("m_Value: 42.5\n", rewritten);
    }

    [Fact]
    public void A_component_without_a_header_of_its_name_is_a_build_error()
    {
        File.Delete(_project.Full(HeaderPath));
        _project.Write("Assets/Scripts/Other.h");

        var error = Assert.Single(ScriptBuilder.CheckComponentHeaders(_project.Root));

        Assert.Contains("Health.h", error.Message);
    }

    [Fact]
    public void Two_headers_with_the_name_of_a_component_are_a_build_error()
    {
        _project.Write("Assets/Other/Health.h");

        var error = Assert.Single(ScriptBuilder.CheckComponentHeaders(_project.Root));

        Assert.Contains("Assets/Other/Health.h", error.Message);
        Assert.Contains(HeaderPath, error.Message);
    }

    [Fact]
    public void One_header_per_component_is_not_an_error_even_when_helper_headers_share_a_name()
    {
        _project.Write("Assets/A/Util.h");
        _project.Write("Assets/B/Util.h");

        Assert.Empty(ScriptBuilder.CheckComponentHeaders(_project.Root));
    }

    [Fact]
    public void A_project_without_script_types_has_no_header_errors()
    {
        File.Delete(SchemaDocument.ProjectSchemaPath(_project.Root));

        Assert.Empty(ScriptBuilder.CheckComponentHeaders(_project.Root));
    }
}

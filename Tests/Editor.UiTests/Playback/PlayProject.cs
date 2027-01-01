using System.Text;
using System.Text.Json.Nodes;
using SDEngine.Editor.Core.Data;
using SDEngine.Editor.Core.Schema;

namespace SDEngine.Editor.UiTests.Playback;

/// <summary>
/// 再生の UI テストが開く、一時のプロジェクト。シーン A と B、Prefab の <c>Spawned</c>、SceneSwitchScript.dll を持つ。
/// A のエンティティの名前で、SceneSwitchScript.dll の SceneSwitchSystem に、再生中の動きを頼む。
/// </summary>
internal sealed class PlayProject : IDisposable
{
    public const string SceneA = "Assets/Scenes/A.scene";
    public const string SpawnedName = "Spawned";
    public const string SpawnedGuid = "d1d1d1d1d1d1d1d1d1d1d1d1d1d1d101";

    private const string SceneAGuid = "c1c1c1c1c1c1c1c1c1c1c1c1c1c1c10a";
    private const string SceneBGuid = "c1c1c1c1c1c1c1c1c1c1c1c1c1c1c10b";
    private static readonly UTF8Encoding s_utf8 = new(false);

    private readonly TempFolder _project = TempFolder.Create();
    private readonly TempFolder _settings = TempFolder.Create();

    /// <param name="namesInA">A に置くエンティティの名前。</param>
    public PlayProject(params string[] namesInA)
    {
        var schema = SchemaDocument.Parse(File.ReadAllText(Path.Combine(
            BuildOutput.RepositoryRoot, "Editor", "Editor.Core", "Protocol", "schema.json")));
        var scenes = Path.Combine(_project.Path, "Assets", "Scenes");
        var settings = Path.Combine(_project.Path, "Assets", "Settings");
        var scripts = Path.Combine(_project.Path, "Library", "ScriptAssemblies");
        foreach (var folder in new[] { scenes, settings, scripts })
        {
            Directory.CreateDirectory(folder);
        }

        WriteAsset(Path.Combine(scenes, "A.scene"), SceneYaml.Write(Scene(schema, namesInA), schema), SceneAGuid);
        WriteAsset(Path.Combine(scenes, "B.scene"), SceneYaml.Write(Scene(schema, "InB"), schema), SceneBGuid);
        // Prefab のファイルは、根が 1 つのシーンと同じ書き方。
        WriteAsset(Path.Combine(_project.Path, "Assets", "Spawned.prefab"), SceneYaml.Write(Scene(schema, SpawnedName), schema), SpawnedGuid);
        File.WriteAllText(
            Path.Combine(settings, "EditorBuildSettings.asset"),
            "%YAML 1.1\n%TAG !u! tag:unity3d.com,2011:\n--- !u!1045 &1\nEditorBuildSettings:\n  m_ObjectHideFlags: 0\n  serializedVersion: 2\n  m_Scenes:\n"
            + $"  - enabled: 1\n    path: Assets/Scenes/A.scene\n    guid: {SceneAGuid}\n"
            + $"  - enabled: 1\n    path: Assets/Scenes/B.scene\n    guid: {SceneBGuid}\n",
            s_utf8);
        // テストの dll と同じ構成のものを写す。
        var configuration = Path.GetFileName(Path.GetDirectoryName(BuildOutput.BinFile("SceneSwitchScript.dll"))!);
        File.Copy(
            Path.Combine(BuildOutput.BuildRoot, "tests", configuration, "SceneSwitchScript.dll"),
            Path.Combine(scripts, "SceneSwitchScript.dll"));
    }

    /// <summary>プロジェクトのフォルダ。</summary>
    public string Root => _project.Path;

    /// <summary>A を開いて、エディタを起動する。<paramref name="runtimeArgument"/> は、ランタイムに渡す引数（<c>--null-render</c> など）。</summary>
    public EditorApp Launch(string runtimeArgument)
    {
        return EditorApp.LaunchProject(_settings.Path, _project.Path, "--scene", SceneA, "--runtime-arg", runtimeArgument);
    }

    public void Dispose()
    {
        _project.Dispose();
        _settings.Dispose();
    }

    private static SceneDocument Scene(SchemaDocument schema, params string[] names)
    {
        var scene = new SceneDocument();
        foreach (var name in names)
        {
            var info = ComponentData.CreateDefault(schema, "EntityInfo");
            info.Set("name", JsonValue.Create(name));
            scene.CreateEntity(EntityId.Parse(Guid.NewGuid().ToString("N")), null, scene.Roots.Count,
                [info, ComponentData.CreateDefault(schema, "Transform")]);
        }
        return scene;
    }

    private static void WriteAsset(string path, string text, string guid)
    {
        File.WriteAllText(path, text, s_utf8);
        File.WriteAllText(path + ".meta", $"fileFormatVersion: 2\nguid: {guid}\nDefaultImporter:\n  userData: \"\"\n", s_utf8);
    }
}

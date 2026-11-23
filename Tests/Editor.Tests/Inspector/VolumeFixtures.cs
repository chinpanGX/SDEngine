using System.Text.Json.Nodes;
using SDEngine.Editor.Core.Assets;
using SDEngine.Editor.Core.Data;
using SDEngine.Editor.Core.Inspector;
using SDEngine.Editor.Core.Inspector.Volume;
using SDEngine.Editor.Core.Schema;
using SDEngine.Editor.Core.Undo;

namespace SDEngine.Editor.Tests;

/// <summary>
/// Volume の Inspector（FR-INS-06）のテスト用の部品。型情報は、リポジトリの schema.json（Volume コンポーネントを持つ）の
/// <c>volumeOverrides</c> を、C++ のテストの exe だけが登録する 2 つのオーバーライド（Tests/Data/Volume/schema_volume_sample.json。
/// 9 種類のパラメータを持つ TestVolumeAll など）に置き換えたもの。
/// </summary>
internal static class VolumeFixtures
{
    public const string ProfilePath = "Assets/Profiles/Sky.volumeprofile";
    public const string EntityName = "Global Volume";

    /// <summary>schema.json の <c>components</c> に、<c>volumeOverrides</c> と <c>enums</c> を見本のもので足した型情報。</summary>
    public static SchemaDocument Schema { get; } = CreateSchema();

    /// <summary><c>volumeOverrides</c> の節だけを、見本のもの（TestVolumeAll、TestVolumeSecond）にした型情報を作る。</summary>
    public static SchemaDocument CreateSchema(Action<JsonArray>? changeOverrides = null)
    {
        var root = JsonNode.Parse(RepoFile.Read("Editor/Editor.Core/Protocol/schema.json"))!.AsObject();
        var sample = JsonNode.Parse(VolumeSamples.ReadData("schema_volume_sample.json"))!.AsObject();
        var overrides = sample["volumeOverrides"]!.AsArray();
        changeOverrides?.Invoke(overrides);
        root["volumeOverrides"] = overrides.DeepClone();
        var enums = root["enums"]!.AsArray();
        foreach (var item in sample["enums"]!.AsArray())
        {
            enums.Add(item!.DeepClone());
        }
        return SchemaDocument.Parse(root.ToJsonString());
    }

    /// <summary>
    /// 使い捨てのプロジェクトの根（一時フォルダ）と、Volume を持つエンティティ（Global Volume）、Profile の置き場、Undo の履歴、
    /// 手書きの Inspector を持つ。<paramref name="profilePath"/> を渡すと、そのパスに見本のファイル（<see cref="VolumeSamples.SampleText"/>）を置いて、
    /// Volume の <c>profile</c> をそのパスにする。
    /// </summary>
    public sealed class Rig : IDisposable
    {
        public Rig(string? profilePath, string? scenePath = null, SchemaDocument? schema = null)
        {
            Schema = schema ?? VolumeFixtures.Schema;
            Root = Path.Combine(Path.GetTempPath(), "sdengine-volume-" + Guid.NewGuid().ToString("N"));
            Directory.CreateDirectory(Root);
            Tracker = new DirtyAssetTracker();
            Store = new VolumeProfileStore(Schema, Root, Tracker);
            Scene = new SceneDocument { FilePath = scenePath is null ? null : Path.Combine(Root, scenePath) };
            Undo = new UndoStack();
            Browser = new FakeBrowser();

            var volume = ComponentData.CreateDefault(Schema, "Volume");
            if (profilePath is not null)
            {
                WriteFile(profilePath, VolumeSamples.SampleText);
                volume.Set("profile", JsonValue.Create(profilePath));
            }
            Entity = Scene.CreateEntity(EntityId.NewId(), null, int.MaxValue, [
                SampleScenes.Info(Schema, EntityName),
                ComponentData.CreateDefault(Schema, "Transform"),
                volume,
            ]);
            Context = new ComponentEditContext(Scene, Entity.Id, Undo, Browser, Schema, Store);
            Editor = new VolumeEditorViewModel(VolumeData, Context);
        }

        public string Root { get; }

        public SchemaDocument Schema { get; }

        public DirtyAssetTracker Tracker { get; }

        public VolumeProfileStore Store { get; }

        public SceneDocument Scene { get; }

        public UndoStack Undo { get; }

        public FakeBrowser Browser { get; }

        public EntityData Entity { get; }

        public ComponentEditContext Context { get; private set; }

        public VolumeEditorViewModel Editor { get; private set; }

        /// <summary>
        /// プロジェクトのアセットの窓口（<see cref="AssetReferenceCatalog"/>）を、文脈に足して Inspector を作り直す。呼ぶ前に、アセットのファイルを置いておく。
        /// </summary>
        public AssetDatabase AttachCatalog()
        {
            var database = new AssetDatabase(Root);
            database.Refresh();
            var catalog = new AssetReferenceCatalog(database, new SDEngine.Editor.Core.Project.PhysicalAssetFileSystem(Root));
            Editor.Dispose();
            Context = Context with { Assets = catalog };
            Editor = new VolumeEditorViewModel(VolumeData, Context);
            return database;
        }

        /// <summary>シーンの中の Volume コンポーネントそのもの。</summary>
        public ComponentData VolumeData => Scene.Find(Entity.Id)!.FindComponent("Volume")!;

        /// <summary>Volume の <c>profile</c>（無いときは空）。</summary>
        public string ProfileValue => VolumeData.Get("profile")?.GetValue<string>() ?? string.Empty;

        /// <summary>いま Volume が指している Profile（メモリ上）。</summary>
        public VolumeProfileDocument Profile => Store.Find(ProfileValue) ?? throw new InvalidOperationException("Profile が無い");

        public string FullPath(string relativePath)
        {
            return Path.Combine(Root, relativePath);
        }

        public void WriteFile(string relativePath, string text)
        {
            var path = FullPath(relativePath);
            Directory.CreateDirectory(Path.GetDirectoryName(path)!);
            File.WriteAllText(path, text);
        }

        public void Dispose()
        {
            Editor.Dispose();
            try
            {
                Directory.Delete(Root, recursive: true);
            }
            catch (IOException)
            {
            }
            catch (UnauthorizedAccessException)
            {
            }
        }
    }
}

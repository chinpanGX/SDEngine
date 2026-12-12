using System.Numerics;
using System.Text;
using System.Text.Json.Nodes;
using SDEngine.Editor.Cli;
using SDEngine.Editor.Core.Assets;
using SDEngine.Editor.Core.Data;
using SDEngine.Editor.Core.Inspector;
using SDEngine.Editor.Core.Prefab;
using SDEngine.Editor.Core.Scene;
using SDEngine.Editor.Core.Schema;
using SDEngine.Editor.Core.Selection;
using SDEngine.Editor.Core.Undo;
using SDEngine.Editor.Tests.PrefabFiles;
using Xunit;

namespace SDEngine.Editor.Tests.Cli;

// prefab のグループ。シーンを保存したプロジェクトを写し、片方を Editor.Cli、もう片方をエディタと同じクラスで操作して、ファイルを比べる。
public sealed class CliPrefabTests
{
    private const string ScenePath = "Assets/test.scene";
    private const string Transform = "Transform";

    // Editor.Cli と同じ型情報（出力のフォルダの schema.json）。
    private static readonly SchemaDocument s_schema =
        SchemaDocument.Parse(File.ReadAllText(Path.Combine(AppContext.BaseDirectory, "schema.json"), Encoding.UTF8));

    private static CliResult Run(string projectRoot, params string[] args)
    {
        using var output = new StringWriter();
        using var error = new StringWriter();
        var code = CliApp.Run([.. args, "--project", projectRoot], output, error);
        return new CliResult(code, output.ToString(), error.ToString());
    }

    private static JsonNode RunOk(string projectRoot, params string[] args)
    {
        var result = Run(projectRoot, args);
        Assert.True(result.ExitCode == 0, result.Error);
        return JsonNode.Parse(result.Output)!;
    }

    /// <summary>エディタの側の 1 回の操作の環境（Editor.Cli と同じく、ファイルから読んだシーンと資産の表）。</summary>
    private sealed record EditorSide(SceneDocument Scene, AssetDatabase Database);

    /// <summary>
    /// シーンを保存したプロジェクトを、比べる側のフォルダに写す。両方を操作したあとに <see cref="AssertSameFiles"/> で比べる。
    /// </summary>
    private sealed class Pair : IDisposable
    {
        public Pair(PrefabTestContext context)
        {
            Actual = context.Files.Root;
            new SceneSerializer(s_schema).Save(context.Scene, Path.Combine(Actual, ScenePath));
            // シーンの .meta を先に作る（両側で別の GUID の .meta ができないように）。
            context.Files.Database.Refresh();
            Expected = Path.Combine(Path.GetTempPath(), "sdengine-cli-expected-" + Guid.NewGuid().ToString("N"));
            foreach (var file in Directory.EnumerateFiles(Actual, "*", SearchOption.AllDirectories))
            {
                var target = Path.Combine(Expected, Path.GetRelativePath(Actual, file));
                Directory.CreateDirectory(Path.GetDirectoryName(target)!);
                File.Copy(file, target);
            }
        }

        public string Actual { get; }

        public string Expected { get; }

        /// <summary>比べる側で、ファイルからシーンを読み、操作し、シーンを保存する。</summary>
        public void Edit(Action<EditorSide> operation)
        {
            var database = new AssetDatabase(Expected);
            database.Refresh();
            var scene = new SceneDocument();
            var path = Path.Combine(Expected, ScenePath);
            new SceneSerializer(s_schema).Load(path, scene, database);
            operation(new EditorSide(scene, database));
            new SceneSerializer(s_schema).Save(scene, path);
        }

        /// <summary>
        /// 2 つのプロジェクトのファイルの並びと中身が同じ。<paramref name="normalize"/> なら、新しくできる ID（GUID、fileID）を
        /// 出てきた順の番号にしてから比べる（それ以外はバイト列で比べる）。
        /// </summary>
        public void AssertSameFiles(bool normalize)
        {
            var actual = Files(Actual);
            Assert.Equal(Files(Expected), actual);
            foreach (var file in actual)
            {
                var expectedPath = Path.Combine(Expected, file);
                var actualPath = Path.Combine(Actual, file);
                if (normalize)
                {
                    Assert.Equal(CliTestHost.NormalizeIds(File.ReadAllText(expectedPath)), CliTestHost.NormalizeIds(File.ReadAllText(actualPath)));
                }
                else
                {
                    CliTestHost.AssertSameBytes(expectedPath, actualPath);
                }
            }
        }

        public void Dispose()
        {
            Directory.Delete(Expected, recursive: true);
        }

        private static List<string> Files(string root)
        {
            return [.. Directory.EnumerateFiles(root, "*", SearchOption.AllDirectories)
                .Select(file => Path.GetRelativePath(root, file).Replace('\\', '/')).Order(StringComparer.Ordinal)];
        }
    }

    private static string GuidOf(PrefabTestContext context, string name) => context.Instance(name).SourcePrefab;

    [Fact]
    public void CreateMatchesPrefabCreator()
    {
        using var context = PrefabTestContext.WithEntity("Box");
        context.Add("Lid", "Box");
        var id = context.Entity("Box").Id;
        using var pair = new Pair(context);

        var json = RunOk(pair.Actual, "prefab", "create", ScenePath, id.ToString(), "Assets/Prefabs");
        pair.Edit(side => Assert.Single(new PrefabCreator(side.Scene, new UndoStack(), side.Database, s_schema)
            .CreateFromEntities([id], "Assets/Prefabs")));

        pair.AssertSameFiles(normalize: true);
        Assert.Equal("Assets/Prefabs/Box.prefab", json["path"]!.GetValue<string>());
        var database = new AssetDatabase(pair.Actual);
        database.Refresh();
        Assert.True(database.TryGetGuid("Assets/Prefabs/Box.prefab", out var guid));
        Assert.Equal(guid.ToString(), json["guid"]!.GetValue<string>());
    }

    [Fact]
    public void CreateVariantAndVariantVerb()
    {
        using var context = PrefabTestContext.WithInstance("Car", "Body");
        var id = context.Entity("Car").Id;
        var source = context.PathOfGuid(GuidOf(context, "Car"))!;
        using var pair = new Pair(context);

        // すでにインスタンスのエンティティから --variant で作る。
        var created = RunOk(pair.Actual, "prefab", "create", ScenePath, id.ToString(), "Assets/Variants", "--variant");
        pair.Edit(side => Assert.Single(new PrefabCreator(side.Scene, new UndoStack(), side.Database, s_schema, new Choice(PrefabCreateKind.Variant))
            .CreateFromEntities([id], "Assets/Variants")));
        pair.AssertSameFiles(normalize: true);

        // Project の Create の Prefab Variant と同じ名前で作る。
        var variant = RunOk(pair.Actual, "prefab", "variant", source);
        pair.Edit(side => Assert.NotNull(new PrefabCreator(side.Scene, new UndoStack(), side.Database, s_schema)
            .CreateVariant(source, Path.ChangeExtension(source, null) + PrefabCreator.VariantSuffix + ".prefab")));
        pair.AssertSameFiles(normalize: true);
        Assert.Equal(Path.ChangeExtension(source, null) + " Variant.prefab", variant["path"]!.GetValue<string>());

        // list は、どちらの Variant も元の Prefab を返す。元の Prefab は Variant でない。
        var list = RunOk(pair.Actual, "prefab", "list")["prefabs"]!.AsArray();
        var byPath = list.ToDictionary(p => p!["path"]!.GetValue<string>(), p => p!);
        Assert.Equal(3, byPath.Count);
        Assert.Null(byPath[source]["variantOf"]);
        Assert.Equal(GuidOf(context, "Car"), byPath[source]["guid"]!.GetValue<string>());
        foreach (var json in new[] { created, variant })
        {
            var entry = byPath[json["path"]!.GetValue<string>()];
            Assert.Equal(json["guid"]!.GetValue<string>(), entry["guid"]!.GetValue<string>());
            Assert.Equal(GuidOf(context, "Car"), entry["variantOf"]!.GetValue<string>());
        }
    }

    [Fact]
    public void PlaceMatchesPrefabInstantiator()
    {
        using var context = PrefabTestContext.WithInstance("Car", "Body");
        var guid = GuidOf(context, "Car");
        var path = context.PathOfGuid(guid)!;
        var ground = context.Entity("Ground").Id;
        using var pair = new Pair(context);

        var json = RunOk(pair.Actual, "prefab", "place", ScenePath, path, "--parent", ground.ToString(), "--position", "[1,2.5,-3]");
        // Prefab は GUID でも指せる。
        RunOk(pair.Actual, "prefab", "place", ScenePath, guid);
        pair.Edit(side =>
        {
            var place = new PrefabInstantiator(side.Scene, new SelectionService(), new UndoStack(), side.Database, s_schema);
            Assert.NotNull(place.Place(guid, ground, new Vector3(1, 2.5f, -3)));
            Assert.NotNull(place.Place(guid, null, null));
        });

        pair.AssertSameFiles(normalize: true);
        var scene = new SceneDocument();
        var database = new AssetDatabase(pair.Actual);
        database.Refresh();
        new SceneSerializer(s_schema).Load(Path.Combine(pair.Actual, ScenePath), scene, database);
        var placed = scene.Find(CliContext.ParseEntityId(json["id"]!.GetValue<string>()))!;
        Assert.Equal(ground, placed.Parent);
        Assert.Equal(guid, placed.PrefabLink!.Instance.SourcePrefab);
    }

    [Fact]
    public void OverridesListsSameItemsAsInspector()
    {
        using var context = PrefabTestContext.WithInstance("Car", "Body");
        context.Edit("Car", Transform, "localPosition.0", 30f);
        context.Edit("Body", Transform, "localPosition.1", -4f);
        context.Add("Extra", "Car");
        var id = context.Entity("Car").Id;
        using var pair = new Pair(context);
        var before = CliTestHost.Hash(Path.Combine(pair.Actual, ScenePath));

        var items = RunOk(pair.Actual, "prefab", "overrides", ScenePath, id.ToString())["items"]!.AsArray();

        IReadOnlyList<OverrideItemViewModel> expected = [];
        pair.Edit(side => expected = new OverridesListViewModel(
            side.Scene, id, new PrefabApplyRevert(side.Scene, new UndoStack(), side.Database, s_schema), s_schema).Items);
        Assert.True(expected.Count >= 3);
        Assert.Equal(expected.Count, items.Count);
        for (var i = 0; i < expected.Count; ++i)
        {
            Assert.Equal(expected[i].Label, items[i]!["label"]!.GetValue<string>());
            Assert.Equal(expected[i].AutomationId, items[i]!["id"]!.GetValue<string>());
            var values = items[i]!["values"]!.AsArray();
            Assert.Equal(
                expected[i].Values.Select(v => (v.Name, v.Original, v.Current)),
                values.Select(v => (v!["name"]!.GetValue<string>(), v["original"]!.GetValue<string>(), v["current"]!.GetValue<string>())));
        }
        Assert.Contains(expected, item => item.Values.Count > 0);
        Assert.Equal(before, CliTestHost.Hash(Path.Combine(pair.Actual, ScenePath)));
    }

    // Car（子 Body）のインスタンスに、値の上書きと足した子 Extra がある状態。
    private static PrefabTestContext WithOverrides()
    {
        var context = PrefabTestContext.WithInstance("Car", "Body");
        context.Edit("Car", Transform, "localPosition.0", 30f);
        context.Edit("Car", Transform, "localScale.2", 2f);
        context.Edit("Body", Transform, "localPosition.1", -4f);
        context.Add("Extra", "Car");
        return context;
    }

    [Theory]
    [InlineData("apply")]
    [InlineData("apply", "--component", Transform)]
    [InlineData("apply", "--field", "Transform.localPosition")]
    [InlineData("apply", "--added")]
    [InlineData("revert")]
    [InlineData("revert", "--component", Transform)]
    [InlineData("revert", "--field", "Transform.localPosition")]
    [InlineData("revert", "--added")]
    public void ApplyAndRevertMatchPrefabApplyRevert(string verb, params string[] options)
    {
        using var context = WithOverrides();
        var added = options is ["--added"];
        var id = context.Entity(added ? "Extra" : "Car").Id;
        using var pair = new Pair(context);

        RunOk(pair.Actual, ["prefab", verb, ScenePath, id.ToString(), .. options]);
        pair.Edit(side =>
        {
            var prefabs = new PrefabApplyRevert(side.Scene, new UndoStack(), side.Database, s_schema);
            Assert.True((verb, options) switch
            {
                ("apply", []) => prefabs.ApplyAll(id),
                ("apply", ["--component", var type]) => prefabs.ApplyComponent(id, type),
                ("apply", ["--field", _]) => prefabs.ApplyProperty(id, Transform, "localPosition"),
                ("apply", ["--added"]) => prefabs.ApplyAddedEntity(id),
                ("revert", []) => prefabs.RevertAll(id),
                ("revert", ["--component", var type]) => prefabs.RevertComponent(id, type),
                ("revert", ["--field", _]) => prefabs.RevertProperty(id, Transform, "localPosition"),
                _ => prefabs.RevertAddedEntity(id),
            });
        });

        // 足したエンティティを Prefab に入れるときは新しい ID ができるので、番号にしてから比べる。ほかはバイト列で一致する。
        pair.AssertSameFiles(normalize: verb == "apply" && options is [] or ["--added"]);
    }

    [Fact]
    public void ApplyToChosenPrefab()
    {
        using var context = WithOverrides();
        var id = context.Entity("Car").Id;
        var guid = GuidOf(context, "Car");
        using var pair = new Pair(context);

        RunOk(pair.Actual, "prefab", "apply", ScenePath, id.ToString(), "--field", "Transform.localPosition", "--to", context.PathOfGuid(guid)!);
        pair.Edit(side => Assert.True(
            new PrefabApplyRevert(side.Scene, new UndoStack(), side.Database, s_schema).ApplyProperty(id, Transform, "localPosition", guid)));

        pair.AssertSameFiles(normalize: false);
    }

    [Theory]
    [InlineData(false)]
    [InlineData(true)]
    public void UnpackAndUnpackCompletely(bool completely)
    {
        using var context = PrefabTestContext.WithNestedInstance("Car", "Wheel", "Body");
        var id = context.Entity("Car").Id;
        using var pair = new Pair(context);

        RunOk(pair.Actual, ["prefab", "unpack", ScenePath, id.ToString(), .. (completely ? new[] { "--completely" } : [])]);
        pair.Edit(side =>
        {
            var unpacker = new PrefabUnpacker(side.Scene, new UndoStack());
            Assert.True(completely ? unpacker.UnpackCompletely([id]) : unpacker.Unpack([id]));
        });

        pair.AssertSameFiles(normalize: false);
    }

    [Fact]
    public void NotPrefabInstanceReturnsOne()
    {
        using var context = PrefabTestContext.WithInstance("Car", "Body");
        var ground = context.Entity("Ground").Id.ToString();
        using var pair = new Pair(context);
        var files = Directory.EnumerateFiles(pair.Actual, "*", SearchOption.AllDirectories).ToList();
        var before = files.Select(CliTestHost.Hash).ToList();

        Assert.Equal(1, Run(pair.Actual, "prefab", "apply", ScenePath, ground).ExitCode);
        Assert.Equal(1, Run(pair.Actual, "prefab", "apply", ScenePath, ground, "--component", Transform).ExitCode);
        Assert.Equal(1, Run(pair.Actual, "prefab", "unpack", ScenePath, ground).ExitCode);
        Assert.Equal(1, Run(pair.Actual, "prefab", "unpack", ScenePath, ground, "--completely").ExitCode);
        Assert.Equal(1, Run(pair.Actual, "prefab", "place", ScenePath, "Assets/None.prefab").ExitCode);
        Assert.Equal(1, Run(pair.Actual, "prefab", "place", ScenePath, new string('0', 32)).ExitCode);

        Assert.Equal(files, Directory.EnumerateFiles(pair.Actual, "*", SearchOption.AllDirectories).ToList());
        Assert.Equal(before, files.Select(CliTestHost.Hash).ToList());
    }

    private sealed class Choice(PrefabCreateKind answer) : IPrefabCreateChoice
    {
        public PrefabCreateKind Ask(string entityName) => answer;
    }
}

using System.Text.Json.Nodes;
using System.Text.RegularExpressions;
using SDEngine.Editor.Core.Inspector.Material;
using SDEngine.Editor.Core.Protocol;
using Xunit;

namespace SDEngine.Editor.Tests.VisualCapture;

// ビジュアルテストのシーン（Assets/VisualTests/）が、エディタで開いたときに参照を全部引けること。
// エディタの走査（AssetDatabase.Refresh）は足りない .meta を書くので使わず、ファイルを読むだけで調べる。
public sealed partial class VisualSceneReferenceTests
{
    private const string VisualTests = "Assets/VisualTests";
    private const string GeneratedMtoon = "Assets/VisualTests/Data/Generated/Mtoon";
    private const string ItemsFolder = "Tests/Scenes/visual";

    // アセットのパスと項目の JSON の中のパスは、デモのプロジェクトの根から引く。項目の JSON 自身は、リポジトリの根の下にある。
    private static readonly string s_demoRoot = Path.Combine(RepoFile.Root, "Samples", "Demo");

    [GeneratedRegex(@"^\s*(?:- )?(\w+):")]
    private static partial Regex KeyLine();

    [GeneratedRegex(@"guid: ([0-9a-fA-F]{32})\b")]
    private static partial Regex GuidReference();

    [GeneratedRegex("""m_Profile: "([^"]*)"\s*$""")]
    private static partial Regex ProfileReference();

    [GeneratedRegex(@"^[0-9a-fA-F]{32}$")]
    private static partial Regex GuidOnly();

    [GeneratedRegex(@"^guid: ([0-9a-fA-F]{32})\s*$", RegexOptions.Multiline)]
    private static partial Regex MetaGuid();

    /// <summary>参照している GUID（どの欄にあるかを添える）と、GUID でない形の参照（誤り）。</summary>
    internal sealed record FoundReferences(List<(string Key, string Guid)> Guids, List<string> Errors);

    internal static FoundReferences References(string text)
    {
        var found = new FoundReferences([], []);
        var key = "";
        foreach (var line in text.Split('\n'))
        {
            // 配列の要素（"- {fileID..."）は欄の名前を持たないので、直前の欄の名前を引き継ぐ。
            var keyMatch = KeyLine().Match(line);
            if (keyMatch.Success)
            {
                key = keyMatch.Groups[1].Value;
            }
            foreach (Match match in GuidReference().Matches(line))
            {
                found.Guids.Add((key, match.Groups[1].Value.ToLowerInvariant()));
            }
            var profile = ProfileReference().Match(line.TrimEnd('\r'));
            if (!profile.Success || profile.Groups[1].Value.Length == 0)
            {
                continue;
            }
            if (GuidOnly().IsMatch(profile.Groups[1].Value))
            {
                found.Guids.Add(("m_Profile", profile.Groups[1].Value.ToLowerInvariant()));
            }
            else
            {
                found.Errors.Add(profile.Groups[1].Value);
            }
        }
        return found;
    }

    private static string Relative(string root, string file) => Path.GetRelativePath(root, file).Replace('\\', '/');

    /// <summary>Assets/ の .meta（元のファイルが隣にあるものだけ）の、GUID と相対パスの組。</summary>
    private static List<(string Guid, string Meta)> AssetMetas()
    {
        var metas = new List<(string, string)>();
        foreach (var meta in Directory.EnumerateFiles(Path.Combine(s_demoRoot, "Assets"), "*.meta", SearchOption.AllDirectories))
        {
            var source = meta[..^".meta".Length];
            var match = MetaGuid().Match(File.ReadAllText(meta));
            if (match.Success && Path.Exists(source))
            {
                metas.Add((match.Groups[1].Value.ToLowerInvariant(), Relative(s_demoRoot, meta)));
            }
        }
        return metas;
    }

    // 生成する VRM は Git に入れない。生成の前だけ、それを指す参照を見逃す。1 つでも生成されていれば、全部を確かめる。
    private static bool MtoonIsGenerated()
    {
        var folder = Path.Combine(s_demoRoot, GeneratedMtoon);
        return Directory.Exists(folder) && Directory.EnumerateFiles(folder, "*.vrm.meta", SearchOption.AllDirectories).Any();
    }

    [Fact]
    public void References_ReadsBothForms()
    {
        var a = new string('a', 32);
        var b = new string('b', 32);
        var c = new string('c', 32);
        var text = $"  m_Materials: [{{fileID: 1, guid: {a}, type: 2}}, {{fileID: 2, guid: {b}, type: 2}}]\n"
            + $"  m_Profile: \"{c}\"\n  m_Profile: \"\"\n  m_Profile: \"Tests/x.volumeprofile\"\n";

        var found = References(text);

        Assert.Equal([a, b, c], found.Guids.Select(reference => reference.Guid));
        Assert.Equal(["Tests/x.volumeprofile"], found.Errors);
    }

    [Fact]
    public void EveryReference_ResolvesInAssetsOrBuiltin()
    {
        var known = AssetMetas().Select(meta => meta.Guid).ToHashSet();
        known.Add(BuiltinAssets.Guid);
        var generated = MtoonIsGenerated();
        var root = Path.Combine(s_demoRoot, VisualTests);
        Assert.True(Directory.Exists(root), $"{VisualTests} が無い");

        var failures = new List<string>();
        var guidReferences = 0;
        var profileReferences = 0;
        foreach (var extension in new[] { ".scene", ".mat", ".volumeprofile" })
        {
            var files = Directory.GetFiles(root, "*" + extension, SearchOption.AllDirectories);
            Assert.True(files.Length >= 1, $"{VisualTests} に {extension} が無い");
            foreach (var file in files)
            {
                var relative = Relative(s_demoRoot, file);
                var found = References(File.ReadAllText(file));
                failures.AddRange(found.Errors.Select(error => $"{relative}: GUID でない参照 {error}"));
                profileReferences += found.Guids.Count(reference => reference.Key == "m_Profile");
                guidReferences += found.Guids.Count(reference => reference.Key != "m_Profile");
                var mtoonScene = extension == ".scene" && relative.StartsWith(VisualTests + "/mtoon/", StringComparison.Ordinal);
                foreach (var (key, guid) in found.Guids)
                {
                    var skipped = !generated && mtoonScene && key is "m_Mesh" or "m_Materials";
                    // エンジンが内蔵するシェーダは、Assets に .meta を持たない。シェーダの欄のときだけ引けたことにする。
                    var builtinShader = key == "m_Shader" && guid is ParticlesUnlitProperties.ShaderGuid or ParticlesLitProperties.ShaderGuid;
                    if (!known.Contains(guid) && !skipped && !builtinShader)
                    {
                        failures.Add($"{relative}: {guid}");
                    }
                }
            }
        }

        Assert.True(failures.Count == 0, "引けない参照:\n" + string.Join("\n", failures.Distinct()));
        Assert.True(guidReferences >= 1, "guid: の形の参照が 1 つも無い");
        Assert.True(profileReferences >= 1, "m_Profile の形の参照が 1 つも無い");
    }

    [Fact]
    public void GuidsInAssets_AreUnique()
    {
        var metas = AssetMetas();
        Assert.NotEmpty(metas);

        var duplicated = metas.GroupBy(meta => meta.Guid).Where(group => group.Count() > 1)
            .Select(group => $"{group.Key}: {string.Join(", ", group.Select(meta => meta.Meta))}");

        Assert.Empty(duplicated);
    }

    [Fact]
    public void VisualItems_PointIntoAssets()
    {
        var generated = MtoonIsGenerated();
        var failures = new List<string>();
        var checkedPaths = 0;
        var items = Directory.GetFiles(Path.Combine(RepoFile.Root, ItemsFolder), "*.json", SearchOption.AllDirectories)
            .Where(file => !file.EndsWith(".regions.json", StringComparison.Ordinal));
        foreach (var file in items)
        {
            var relative = Relative(RepoFile.Root, file);
            var item = JsonNode.Parse(File.ReadAllText(file))!;
            if ((string?)item["kind"] == "editor")
            {
                // エディタの画面を撮る項目は、専用のプロジェクトのシーンを使う。ほかの機能の項目が、この除外で検査を逃れないようにする。
                if (!relative.StartsWith(ItemsFolder + "/editor/", StringComparison.Ordinal))
                {
                    failures.Add($"{relative}: kind が editor の項目が {ItemsFolder}/editor/ の外にある");
                }
                continue;
            }
            var paths = new List<string>();
            CollectPaths(item, paths);
            foreach (var path in paths)
            {
                checkedPaths++;
                var full = Path.Combine(s_demoRoot, path);
                var missingIsAllowed = !generated && path == GeneratedMtoon;
                if (!path.StartsWith("Assets/", StringComparison.Ordinal))
                {
                    failures.Add($"{relative}: Assets/ の外を指す {path}");
                }
                else if (!Path.Exists(full) && !missingIsAllowed)
                {
                    failures.Add($"{relative}: 無いパスを指す {path}");
                }
            }
        }

        Assert.True(failures.Count == 0, string.Join("\n", failures));
        Assert.True(checkedPaths >= 1, "確かめたパスが 1 つも無い");
    }

    // 組み込みのシーンの項目は、これらの欄を持たないので、何も集まらない。
    private static void CollectPaths(JsonNode? node, List<string> paths)
    {
        if (node is JsonArray array)
        {
            foreach (var element in array)
            {
                CollectPaths(element, paths);
            }
        }
        else if (node is JsonObject json)
        {
            foreach (var (name, value) in json)
            {
                if (name is "scene" or "render_pipeline_asset" && value is JsonValue)
                {
                    paths.Add((string)value!);
                }
                else if (name == "asset_roots" && value is JsonArray roots)
                {
                    paths.AddRange(roots.Select(root => (string)root!));
                }
                else
                {
                    CollectPaths(value, paths);
                }
            }
        }
    }
}

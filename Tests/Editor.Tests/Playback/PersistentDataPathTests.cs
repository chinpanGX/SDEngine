using System.IO;
using System.Text.Json;
using SDEngine.Editor.Core.Playback;
using Xunit;

namespace SDEngine.Editor.Tests.Playback;

// 保存のフォルダを、エディタがランタイムと同じ決まりで求める
public sealed class PersistentDataPathTests : IDisposable
{
    private readonly string _temp = Directory.CreateTempSubdirectory("sdengine-data-path-").FullName;

    public void Dispose()
    {
        Directory.Delete(_temp, recursive: true);
    }

    [Fact]
    public void Resolve_UsesTheLastArgument()
    {
        var first = Path.Combine(_temp, "A");
        var last = Path.Combine(_temp, "B");
        Assert.Equal(last, PersistentDataPath.Resolve(null, ["--persistent-data-dir", first, "--null-render", "--persistent-data-dir", last], null));

        var localLow = Path.Combine(_temp, "LocalLow");
        var project1 = MakeProject("P1", Asset("Co", "One"));
        var project2 = MakeProject("P2", Asset("Co", "Two"));
        Assert.Equal(
            Path.Combine(localLow, "Co", "Two"),
            PersistentDataPath.Resolve(null, ["--project-dir", project1, "--project-dir", project2], localLow));
        // 引数の根は、エディタが開いている根より先に使う。
        Assert.Equal(Path.Combine(localLow, "Co", "Two"), PersistentDataPath.Resolve(project1, ["--project-dir", project2], localLow));
    }

    [Fact]
    public void Resolve_WithoutAProjectOrLocalLow_IsNull()
    {
        Assert.Null(PersistentDataPath.Resolve(null, [], Path.Combine(_temp, "LocalLow")));
        Assert.Null(PersistentDataPath.Resolve(MakeProject("Demo", Asset("Co", "Game")), [], null));
    }

    [Fact]
    public void Resolve_ReadsTheSavedSettings()
    {
        var localLow = Path.Combine(_temp, "LocalLow");
        var fallback = Path.Combine(localLow, "DefaultCompany", "Demo");

        Assert.Equal(fallback, Resolve(null));
        Assert.Equal(fallback, Resolve(Header + "PlayerSettings:\n  - companyName: X\n  - productName: Y\n"));
        Assert.Equal(fallback, Resolve(Header + "Other:\n  companyName: X\n  productName: Y\n"));
        Assert.Equal(fallback, Resolve(Asset("DefaultCompany", "")));
        Assert.Equal(Path.Combine(localLow, "会社", "Game"), Resolve(Asset("会社", "Game")));

        string? Resolve(string? asset)
        {
            var root = MakeProject("Demo", asset);
            return PersistentDataPath.Resolve(root, [], localLow);
        }
    }

    [Fact]
    public void Resolve_MatchesTheSharedTable()
    {
        const string Root = "C:/root";
        using var table = JsonDocument.Parse(RepoFile.Read(Path.Combine("Tests", "Data", "PersistentDataPath", "names.json")));
        var rows = table.RootElement.GetProperty("rows").EnumerateArray().ToList();
        Assert.Equal(41, rows.Count);

        foreach (var row in rows)
        {
            var company = row.GetProperty("company").GetString()!;
            var product = row.GetProperty("product").GetString()!;
            var relative = row.GetProperty("path").GetString();
            var expected = relative switch
            {
                null => null,
                "" => Root,
                _ => Root + "/" + relative,
            };

            var actual = PersistentDataPath.Combine(Root, company, product)?.Replace('\\', '/');

            Assert.True(expected == actual, $"会社名 [{company}]、製品名 [{product}]: 期待 [{expected}]、結果 [{actual}]");
        }
    }

    private const string Header = "%YAML 1.1\n%TAG !u! tag:unity3d.com,2011:\n--- !u!129 &1\n";

    private static string Asset(string company, string product)
    {
        return Header + $"PlayerSettings:\n  companyName: \"{company}\"\n  productName: \"{product}\"\n  bundleVersion: 0.1.0\n";
    }

    // 同じ名前で作り直すと、前の設定のファイルを消す。
    private string MakeProject(string name, string? asset)
    {
        var root = Path.Combine(_temp, name);
        var file = Path.Combine(root, "Assets", "Settings", "ProjectSettings.asset");
        Directory.CreateDirectory(Path.GetDirectoryName(file)!);
        File.Delete(file);
        if (asset is not null)
        {
            File.WriteAllText(file, asset);
        }
        return root;
    }
}

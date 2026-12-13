using System.Text.Json.Nodes;
using Xunit;

namespace SDEngine.Editor.Tests.Cli;

// validate（シーンの問題を集めて返す。ファイルは変えない）。
public sealed class CliValidateTests
{
    private const string CameraId = "a1a1a1a1a1a1a1a1a1a1a1a1a1a1a102";
    private const string CubeId = "a1a1a1a1a1a1a1a1a1a1a1a1a1a1a103";
    private const string MissingGuid = "0123456789abcdef0123456789abcdef";

    // カメラを持ち、参照が内蔵アセットだけのシーンを、一時のプロジェクトに写す。
    private static string CopyBasic(CliTestHost host)
    {
        var path = host.PathOf("Assets/test.scene");
        File.Copy(Path.Combine(RepoFile.Root, "Tests", "Scenes", "inspector_basic.scene"), path);
        return path;
    }

    private static JsonArray Validate(CliTestHost host, string path)
    {
        var before = CliTestHost.Hash(path);
        var result = host.Run("validate", path);
        Assert.True(result.ExitCode == 0, result.Error);
        Assert.Equal(before, CliTestHost.Hash(path));
        var json = JsonNode.Parse(result.Output)!;
        var issues = json["issues"]!.AsArray();
        Assert.Equal(issues.Count == 0, json["ok"]!.GetValue<bool>());
        return issues;
    }

    private static void RunOk(CliTestHost host, params string[] args)
    {
        var result = host.Run(args);
        Assert.True(result.ExitCode == 0, result.Error);
    }

    [Fact]
    public void ReportsMissingAssetMissingPrefabAndNoCamera()
    {
        // 無い GUID のマテリアル。
        using (var host = new CliTestHost())
        {
            var path = CopyBasic(host);
            RunOk(host, "set-field", path, CubeId, "MeshRenderer.materials.0", $$"""{"guid":"{{MissingGuid}}","fileID":2100000}""");
            var issue = Assert.Single(Validate(host, path))!;
            Assert.Equal("missingAsset", issue["kind"]!.GetValue<string>());
            Assert.Equal(CubeId, issue["entity"]!.GetValue<string>());
            Assert.Equal("MeshRenderer", issue["component"]!.GetValue<string>());
            Assert.Equal("materials", issue["field"]!.GetValue<string>());
            Assert.Contains(MissingGuid, issue["message"]!.GetValue<string>(), StringComparison.Ordinal);
        }

        // 元の Prefab を消したインスタンス。
        using (var host = new CliTestHost())
        {
            var path = CopyBasic(host);
            RunOk(host, "prefab", "create", path, CubeId, "Assets/Prefabs");
            var prefab = host.PathOf("Assets/Prefabs/Cube.prefab");
            File.Delete(prefab);
            File.Delete(prefab + ".meta");
            var issue = Assert.Single(Validate(host, path))!;
            Assert.Equal("missingPrefab", issue["kind"]!.GetValue<string>());
            Assert.NotEmpty(issue["message"]!.GetValue<string>());
        }

        // カメラの無いシーン。
        using (var host = new CliTestHost())
        {
            var path = CopyBasic(host);
            RunOk(host, "delete", path, CameraId);
            var issue = Assert.Single(Validate(host, path))!;
            Assert.Equal("noCamera", issue["kind"]!.GetValue<string>());
            Assert.Null(issue["entity"]);
            Assert.NotEmpty(issue["message"]!.GetValue<string>());
        }
    }

    [Fact]
    public void CompleteSceneIsOk()
    {
        using var host = new CliTestHost();
        var path = CopyBasic(host);
        Assert.Empty(Validate(host, path));
    }

    [Fact]
    public void BrokenSceneReturnsOne()
    {
        using var host = new CliTestHost();
        var path = host.PathOf("Assets/broken.scene");
        File.WriteAllText(path, "%YAML 1.1\n--- !u!1 &1\nGameObject:\n  m_Component: [\n");
        var broken = host.Run("validate", path);
        Assert.Equal(1, broken.ExitCode);
        Assert.Empty(broken.Output);
        Assert.Equal(1, host.Run("validate", host.PathOf("Assets/none.scene")).ExitCode);
    }
}

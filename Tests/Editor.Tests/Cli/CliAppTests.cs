using System.Text.Json.Nodes;
using Xunit;

namespace SDEngine.Editor.Tests.Cli;

// Editor.Cli の土台（使い方、終了コード、save と check、--out）。
public sealed class CliAppTests
{
    [Theory]
    [InlineData]
    [InlineData("help")]
    public void HelpPrintsUsage(params string[] args)
    {
        using var host = new CliTestHost();
        var result = host.Run(args);
        Assert.Equal(0, result.ExitCode);
        Assert.Contains("Editor.Cli", result.Output);
        Assert.Equal("", result.Error);
    }

    [Theory]
    [InlineData("frobnicate")]
    [InlineData("nosuchgroup", "list")]
    [InlineData("prefab", "frobnicate")]
    [InlineData("prefab")]
    [InlineData("save")]
    [InlineData("check", "a.scene", "--nosuchoption")]
    public void UsageErrorsReturnTwo(params string[] args)
    {
        using var host = new CliTestHost();
        var result = host.Run(args);
        Assert.Equal(2, result.ExitCode);
        Assert.Equal("", result.Output);
        Assert.Contains("Editor.Cli", result.Error);
    }

    // 今の形 = 移行が要らず（migrated が偽）、エディタで保存した形のままのシーン。Tests/Scenes には、手で書いて
    // 後から足したフィールドを省いたもの（読めるが、保存すると既定値が足される）も多いので、それらは今の形にしてから比べる。
    [Fact]
    public void SaveWithoutChangesMatchesEveryCurrentScene()
    {
        using var host = new CliTestHost();
        var folder = Path.Combine(RepoFile.Root, "Tests", "Scenes");
        var compared = 0;
        foreach (var source in Directory.EnumerateFiles(folder, "*.scene"))
        {
            var check = host.Run("check", source);
            Assert.True(check.ExitCode == 0, $"{source}: {check.Error}");
            var json = JsonNode.Parse(check.Output)!;
            if (json["migrated"]!.GetValue<bool>())
            {
                continue;
            }
            var before = CliTestHost.Hash(source);
            var output = host.PathOf("out/" + Path.GetFileName(source));
            var save = host.Run("save", source, "--out", output);
            Assert.True(save.ExitCode == 0, $"{source}: {save.Error}");
            Assert.Equal(before, CliTestHost.Hash(source));

            if (json["roundTrip"]!.GetValue<bool>())
            {
                CliTestHost.AssertSameBytes(source, output);
                compared++;
                continue;
            }
            // 保存した形は今の形: もう一度 check すると roundTrip が真で、もう一度 save しても同じバイト列。
            var again = JsonNode.Parse(host.Run("check", output).Output)!;
            Assert.True(again["roundTrip"]!.GetValue<bool>(), $"保存した形の roundTrip が偽: {source}");
            var second = host.PathOf("out2/" + Path.GetFileName(source));
            Assert.Equal(0, host.Run("save", output, "--out", second).ExitCode);
            CliTestHost.AssertSameBytes(output, second);
        }
        Assert.True(compared > 0, "今の形のシーンが Tests/Scenes に無い");
    }

    [Fact]
    public void MissingFileReturnsOneWithEmptyOutput()
    {
        using var host = new CliTestHost();
        foreach (var verb in new[] { "save", "check" })
        {
            var result = host.Run(verb, "Assets/nosuch.scene");
            Assert.Equal(1, result.ExitCode);
            Assert.Equal("", result.Output);
            Assert.Contains("nosuch.scene", result.Error);
            Assert.EndsWith("\n", result.Error);
            Assert.Single(result.Error.Split('\n', StringSplitOptions.RemoveEmptyEntries));
        }
        Assert.False(File.Exists(host.PathOf("Assets/nosuch.scene")));
    }

    [Fact]
    public void OutLeavesSourceUntouched()
    {
        using var host = new CliTestHost();
        var source = host.PathOf("Assets/basic.scene");
        File.Copy(Path.Combine(RepoFile.Root, "Tests", "Scenes", "inspector_basic.scene"), source);
        var before = CliTestHost.Hash(source);
        var writeTime = File.GetLastWriteTimeUtc(source);

        var result = host.Run("save", "Assets/basic.scene", "--out", "Assets/copy.scene");

        Assert.Equal(0, result.ExitCode);
        Assert.Equal("", result.Error);
        Assert.Equal(before, CliTestHost.Hash(source));
        Assert.Equal(writeTime, File.GetLastWriteTimeUtc(source));
        Assert.True(File.Exists(host.PathOf("Assets/copy.scene")));
        var json = JsonNode.Parse(result.Output)!;
        Assert.Equal("Assets/copy.scene", json["path"]!.GetValue<string>());
        Assert.EndsWith("}\n", result.Output);
        // 書き込みの一時ファイルが残らない。
        Assert.Empty(Directory.EnumerateFiles(host.Root, "*.tmp", SearchOption.AllDirectories));
    }

    [Fact]
    public void NormalizeIdsNumbersInOrderOfAppearance()
    {
        var text = "--- !u!1 &-42\n  m_Guid: 0123456789abcdef0123456789abcdef\n  ref: {fileID: -42}\n  other: {fileID: 7}\n";
        var expected = "--- !u!1 &<id0>\n  m_Guid: <guid0>\n  ref: {fileID: <id0>}\n  other: {fileID: <id1>}\n";
        Assert.Equal(expected, CliTestHost.NormalizeIds(text));
    }
}

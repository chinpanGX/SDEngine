using SDEngine.Editor.Core.Connection;
using SDEngine.Editor.Core.Scripts;
using SDEngine.Editor.Core.Settings;
using Xunit;

namespace SDEngine.Editor.Tests.Settings;

// --project と --scene の読み取りと、一式、開発のツリー、その他の場所での開き方。
public sealed class EditorProjectTests : IDisposable
{
    // P は出力の下に置く。カレントディレクトリと同じドライブでないと、相対パスの --project を試せない。
    private readonly string _projects = CreateFolder(AppContext.BaseDirectory);

    // リポジトリの中に置くと、上へ探したときに本物の SDEngine.slnx が見つかり、Other が「その他」にならない。
    private readonly string _places = CreateFolder(Path.GetTempPath());

    public EditorProjectTests()
    {
        WriteEmpty(Path.Combine(_projects, "P", "Assets", "Scenes", "a.scene"));
        Directory.CreateDirectory(Path.Combine(_projects, "P2", "Assets"));
        WriteEmpty(Path.Combine(_projects, "P2", "x.scene"));
        Directory.CreateDirectory(Path.Combine(_projects, "NoAssets"));
        WriteEmpty(Path.Combine(_places, "Repo", "SDEngine.slnx"));
        Directory.CreateDirectory(Path.Combine(_places, "Repo", "bin"));
        Directory.CreateDirectory(Path.Combine(_places, "Repo", "Samples", "Demo", "Assets"));
        Directory.CreateDirectory(Path.Combine(_places, "Other", "bin"));
        CreatePackage(Path.Combine(_places, "Repo", "Build", "dist", "pkg"));
        CreatePackage(Path.Combine(_places, "Other", "pkg"));
    }

    public void Dispose()
    {
        Directory.Delete(_projects, recursive: true);
        Directory.Delete(_places, recursive: true);
    }

    // 引数は | で区切る。{P} などは、作ったフォルダの絶対パスに置き換える。
    [Theory]
    [InlineData("--project|{P}", @"{Repo}\bin", "{P}", null, "{Repo}", false)]
    [InlineData(@"--project|{P}\", @"{Repo}\bin", "{P}", null, "{Repo}", false)]
    [InlineData("--project|{P}|--scene|Assets/Scenes/a.scene", @"{Repo}\bin", "{P}", @"{P}\Assets\Scenes\a.scene", "{Repo}", false)]
    [InlineData(@"--project|{P}|--scene|{P:upper}\Assets\Scenes\a.scene", @"{Repo}\bin", "{P}", @"{P:upper}\Assets\Scenes\a.scene", "{Repo}", false)]
    [InlineData("--project|{P}|--scene|Assets/../Assets/Scenes/none.scene", @"{Repo}\bin", "{P}", @"{P}\Assets\Scenes\none.scene", "{Repo}", false)]
    [InlineData("", @"{Repo}\bin", @"{Repo}\Samples\Demo", null, "{Repo}", false)]
    [InlineData("--scene|Assets/t.scene", @"{Repo}\bin", @"{Repo}\Samples\Demo", @"{Repo}\Samples\Demo\Assets\t.scene", "{Repo}", false)]
    [InlineData("", @"{Repo}\Build\dist\pkg", null, null, null, true)]
    [InlineData("--scene|Assets/a.scene", @"{Other}\pkg", null, null, null, true)]
    [InlineData("--project|{P}", @"{Repo}\Build\dist\pkg", "{P}", null, null, false)]
    [InlineData("--project|{P}", @"{Other}\bin", "{P}", null, null, false)]
    [InlineData("", @"{Other}\bin", null, null, null, false)]
    [InlineData("--project|{P}|--project|{P2}", @"{Repo}\bin", "{P}", null, "{Repo}", false)]
    // ランタイムに渡す値は、エディタの引数として読まない。
    [InlineData("--runtime-arg|--scene|--runtime-arg|{P2}", @"{Repo}\bin", @"{Repo}\Samples\Demo", null, "{Repo}", false)]
    public void ReadsTheProjectAndTheScene(
        string arguments, string baseDirectory, string? root, string? scenePath, string? engineSourceRoot, bool startsHub)
    {
        var args = Arguments(arguments);

        // AppContext.BaseDirectory と同じく、末尾に区切りを付けて渡す。
        var project = EditorProject.FromArgs(args, Expand(baseDirectory) + Path.DirectorySeparatorChar);

        Assert.Equal(Expand(root), project.Root);
        Assert.Equal(Expand(scenePath), project.ScenePath);
        Assert.Equal(Expand(engineSourceRoot), project.EngineSourceRoot);
        Assert.Equal(startsHub, project.StartsHub);
        Assert.Equal(args.Contains("--project"), project.HasProjectArgument);
    }

    [Theory]
    [InlineData("--project", @"{Repo}\bin", "--project")]
    [InlineData("--project|", @"{Repo}\bin", "--project")]
    [InlineData("--project|--scene", @"{Repo}\bin", "--project")]
    [InlineData("--project|{NoAssets}", @"{Repo}\bin", "Assets/", "{NoAssets}")]
    [InlineData("--project|{P}|--scene", @"{Repo}\bin", "--scene")]
    [InlineData("--project|{P}|--scene|", @"{Repo}\bin", "--scene")]
    [InlineData("--project|{P}|--scene|../P2/x.scene", @"{Repo}\bin", "--scene")]
    [InlineData(@"--project|{P}|--scene|{P2}\x.scene", @"{Repo}\bin", "--scene")]
    [InlineData("--scene|Assets/a.scene", @"{Other}\bin", "--scene")]
    public void InvalidArgumentsAreErrorsWithTheReason(string arguments, string baseDirectory, params string[] reasons)
    {
        var exception = Assert.Throws<ArgumentException>(() => EditorProject.FromArgs(Arguments(arguments), Expand(baseDirectory)!));

        Assert.All(reasons, reason => Assert.Contains(Expand(reason)!, exception.Message));
    }

    [Fact]
    public void RelativeProjectStartsFromTheCurrentDirectory()
    {
        var expected = Expand("{P}")!;

        var project = EditorProject.FromArgs(
            ["--project", Path.GetRelativePath(Directory.GetCurrentDirectory(), expected)], Expand(@"{Repo}\bin")!);

        Assert.Equal(expected, project.Root);
    }

    // 先頭に足す。ランタイムは同じ引数の後ろの値を使うので、--runtime-arg で渡した値が勝つ。
    [Theory]
    [InlineData("--project|{P}|--runtime-arg|--null-render", "--project-dir|{P}|--null-render")]
    [InlineData("--project|{P}|--runtime-arg|--project-dir|--runtime-arg|X", "--project-dir|{P}|--project-dir|X")]
    [InlineData("", "")]
    public void TheRuntimeGetsTheProjectDirectoryOnlyWhenGiven(string arguments, string expected)
    {
        string[] args = [.. Arguments(arguments), "--no-spawn", "--port", "1234"];
        var startup = RuntimeStartupOptions.FromArgs(args);

        var added = EditorProject.FromArgs(args, Expand(@"{Repo}\bin")!).AddProjectDirectory(startup);

        Assert.Equal(Arguments(expected), added.RuntimeArguments);
        Assert.Equal(startup, added with { RuntimeArguments = startup.RuntimeArguments });
    }

    private string[] Arguments(string text) => text.Length == 0 ? [] : [.. text.Split('|').Select(value => Expand(value)!)];

    private string? Expand(string? text) => text?
        .Replace("{P:upper}", Path.Combine(_projects, "P").ToUpperInvariant())
        .Replace("{P}", Path.Combine(_projects, "P"))
        .Replace("{P2}", Path.Combine(_projects, "P2"))
        .Replace("{NoAssets}", Path.Combine(_projects, "NoAssets"))
        .Replace("{Repo}", Path.Combine(_places, "Repo"))
        .Replace("{Other}", Path.Combine(_places, "Other"));

    private static string CreateFolder(string parent) =>
        Directory.CreateDirectory(Path.Combine(parent, Guid.NewGuid().ToString("N"))).FullName;

    private static void CreatePackage(string directory)
    {
        Directory.CreateDirectory(Path.Combine(directory, "include"));
        WriteEmpty(Path.Combine(directory, ScriptBuildEnvironment.EngineLibraryName));
    }

    private static void WriteEmpty(string path)
    {
        Directory.CreateDirectory(Path.GetDirectoryName(path)!);
        File.WriteAllText(path, "");
    }
}

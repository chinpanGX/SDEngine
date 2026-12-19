using SDEngine.Editor.Core.Assets;
using SDEngine.Editor.Core.Scripts;
using SDEngine.Editor.Tests.Fakes;
using Xunit;

namespace SDEngine.Editor.Tests.Scripts;

public sealed class ScriptBuildCoordinatorTests : IDisposable
{
    private readonly string _projectDir = Path.Combine(Path.GetTempPath(), "SDEngineCoordinator_" + Guid.NewGuid().ToString("N"));
    private readonly FakeFileChangeSource _source = new();
    private readonly ScriptChangeRecorder _recorder;
    private readonly ScriptBuildCoordinator _coordinator;
    private int _builds;

    public ScriptBuildCoordinatorTests()
    {
        _recorder = new ScriptChangeRecorder(_source);
        _coordinator = new ScriptBuildCoordinator(_recorder, _projectDir, _ =>
        {
            _builds++;
            return new ScriptBuildResult([], []);
        });
    }

    public void Dispose()
    {
        _recorder.Dispose();
        if (Directory.Exists(_projectDir))
        {
            Directory.Delete(_projectDir, recursive: true);
        }
    }

    private string AssetPath(string name) => Path.Combine(_projectDir, "Assets", name);

    [Fact]
    public void CppChange_BuildsOnceOnlyWhenFocusReturns()
    {
        _source.Raise(new FileChange(AssetPath("Player.cpp"), FileChangeKind.Changed));
        _source.Raise(new FileChange(AssetPath("Player.cpp"), FileChangeKind.Changed));

        Assert.Equal(0, _builds);

        Assert.True(_coordinator.OnActivated());
        Assert.False(_coordinator.OnActivated());

        Assert.Equal(1, _builds);
        Assert.NotNull(_coordinator.LastResult);
    }

    [Fact]
    public void NoRecord_FocusReturnDoesNotBuild()
    {
        Assert.False(_coordinator.OnActivated());
        Assert.Equal(0, _builds);
        Assert.Null(_coordinator.LastResult);
    }

    [Theory]
    [InlineData("Logo.png")]
    [InlineData("Scene.scene")]
    [InlineData("Player.cpp.meta")]
    public void NonScriptChange_IsNotRecorded(string name)
    {
        _source.Raise(new FileChange(AssetPath(name), FileChangeKind.Changed));

        Assert.False(_recorder.HasChanges);
        Assert.False(_coordinator.OnActivated());
        Assert.Equal(0, _builds);
    }

    [Theory]
    [InlineData("Player.CPP", FileChangeKind.Created)]
    [InlineData("Player.h", FileChangeKind.Deleted)]
    [InlineData("Game.asmdef", FileChangeKind.Changed)]
    public void ScriptChange_IsRecordedForEveryKind(string name, FileChangeKind kind)
    {
        _source.Raise(new FileChange(AssetPath(name), kind));

        Assert.True(_recorder.HasChanges);
    }

    [Fact]
    public void Startup_BuildsWhenDllMissingOrOlder_AndSkipsWhenUpToDate()
    {
        Directory.CreateDirectory(Path.Combine(_projectDir, "Assets"));
        var script = AssetPath("Player.cpp");
        File.WriteAllText(script, "");
        var outDir = ScriptBuilder.OutputDirectory(_projectDir);
        Directory.CreateDirectory(outDir);
        var dll = Path.Combine(outDir, "Assembly-Cpp.dll");

        Assert.True(_coordinator.BuildOnStartup());

        File.WriteAllText(dll, "");
        File.SetLastWriteTimeUtc(script, DateTime.UtcNow.AddMinutes(-10));
        File.SetLastWriteTimeUtc(dll, DateTime.UtcNow);
        Assert.False(_coordinator.BuildOnStartup());

        File.SetLastWriteTimeUtc(script, DateTime.UtcNow.AddMinutes(10));
        Assert.True(_coordinator.BuildOnStartup());

        Assert.Equal(2, _builds);
    }

    [Fact]
    public void Startup_ReadsTheTestAssembliesFolderToo()
    {
        Directory.CreateDirectory(Path.Combine(_projectDir, "Assets"));
        var script = AssetPath("PlayerTests.cpp");
        File.WriteAllText(script, "");
        var testOutDir = ScriptBuilder.TestOutputDirectory(_projectDir);
        Directory.CreateDirectory(testOutDir);
        var testDll = Path.Combine(testOutDir, "PlayerTests.dll");
        File.WriteAllText(testDll, "");
        var scriptTime = DateTime.UtcNow.AddMinutes(-20);
        File.SetLastWriteTimeUtc(script, scriptTime);
        File.SetLastWriteTimeUtc(testDll, scriptTime.AddMinutes(10));

        Assert.False(_coordinator.BuildOnStartup());

        var outDir = ScriptBuilder.OutputDirectory(_projectDir);
        Directory.CreateDirectory(outDir);
        var gameDll = Path.Combine(outDir, "Assembly-Cpp.dll");
        File.WriteAllText(gameDll, "");
        File.SetLastWriteTimeUtc(gameDll, scriptTime.AddMinutes(10));
        File.SetLastWriteTimeUtc(testDll, scriptTime.AddMinutes(-10));

        Assert.True(_coordinator.BuildOnStartup());
    }

    [Theory]
    [InlineData(typeof(IOException))]
    [InlineData(typeof(UnauthorizedAccessException))]
    [InlineData(typeof(InvalidOperationException))]
    public void BuildThrows_FocusReturnReportsFailureWithoutThrowing(Type exceptionType)
    {
        var coordinator = new ScriptBuildCoordinator(_recorder, _projectDir,
            _ => throw (Exception)Activator.CreateInstance(exceptionType, "書き込めません")!);
        ScriptBuildResult? reported = null;
        coordinator.BuildCompleted += result => reported = result;
        _source.Raise(new FileChange(AssetPath("Player.cpp"), FileChangeKind.Changed));

        Assert.True(coordinator.OnActivated());

        Assert.NotNull(reported);
        Assert.False(reported.Succeeded);
        var error = Assert.Single(reported.Errors);
        Assert.Contains("書き込めません", error.Message);
        Assert.Same(reported, coordinator.LastResult);
        Assert.False(_recorder.HasChanges);
    }

    [Fact]
    public void Startup_NoScripts_DoesNotBuild()
    {
        Directory.CreateDirectory(Path.Combine(_projectDir, "Assets"));
        File.WriteAllText(AssetPath("Logo.png"), "");

        Assert.False(_coordinator.BuildOnStartup());
        Assert.Equal(0, _builds);
    }
}

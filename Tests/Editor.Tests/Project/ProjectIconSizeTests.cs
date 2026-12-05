using System.IO;
using SDEngine.Editor.Core.Project;
using SDEngine.Editor.Tests.Fakes;
using Xunit;

namespace SDEngine.Editor.Tests.Project;

// Project のアイコンの大きさ: 範囲への寄せ方と丸め、一覧の表示への切り替え、設定のファイルとの往復。
public sealed class ProjectIconSizeTests : IDisposable
{
    private readonly string _directory = Path.Combine(Path.GetTempPath(), "SDEngine.Tests", Guid.NewGuid().ToString("N"));

    public void Dispose()
    {
        if (Directory.Exists(_directory))
        {
            Directory.Delete(_directory, recursive: true);
        }
    }

    private static ProjectViewModel Create(string? settingsFile = null) =>
        new(new InMemoryAssetFileSystem("Assets/Textures/Brick.png"), settingsFile: settingsFile);

    // 設定のフォルダは作らない（保存のときに作られることも確かめる）。
    private string SettingsFile() => Path.Combine(_directory, "Project.json");

    private string SettingsFile(string content)
    {
        Directory.CreateDirectory(_directory);
        File.WriteAllText(SettingsFile(), content);
        return SettingsFile();
    }

    [Theory]
    [InlineData(10, 32)]
    [InlineData(32.4, 32)]
    [InlineData(33, 33)]
    [InlineData(47.6, 48)]   // 1 px に丸める
    [InlineData(64, 64)]
    [InlineData(200, 96)]
    [InlineData(double.NaN, 64)]
    public void IconSizeIsClampedToRange(double input, double expected)
    {
        var vm = Create();
        vm.IconSize = input;
        Assert.Equal(expected, vm.IconSize);
    }

    [Fact]
    public void DefaultIsIconModeAt64()
    {
        var vm = Create();
        Assert.Equal(64, ProjectViewSettings.DefaultIconSize);
        Assert.Equal(64, vm.IconSize);
        Assert.False(vm.IsListMode);
        Assert.Equal(64, new ProjectViewModel().IconSize);
    }

    [Fact]
    public void LeftEndSwitchesToListMode()
    {
        var vm = Create();
        var changed = new List<string?>();
        vm.PropertyChanged += (_, e) => changed.Add(e.PropertyName);
        vm.IconSize = ProjectViewModel.MinIconSize;
        Assert.True(vm.IsListMode);
        Assert.Contains(nameof(ProjectViewModel.IconSize), changed);
        Assert.Contains(nameof(ProjectViewModel.IsListMode), changed);
        vm.IconSize = 33;
        Assert.False(vm.IsListMode);   // 33〜96 px はアイコンの表示
        vm.IconSize = ProjectViewModel.MaxIconSize;
        Assert.False(vm.IsListMode);
    }

    [Fact]
    public void IconSizeRoundTripsThroughSettingsFile()
    {
        var file = SettingsFile();
        Create(file).IconSize = 80;
        Assert.True(File.Exists(file));
        var reopened = Create(file);
        Assert.Equal(80, reopened.IconSize);
        reopened.IconSize = 32;
        Assert.True(Create(file).IsListMode);
    }

    [Fact]
    public void BrokenOrMissingSettingsFileFallsBackToDefault()
    {
        Assert.Equal(64, Create(SettingsFile("{ broken")).IconSize);
        Assert.Equal(64, Create(SettingsFile("null")).IconSize);
        Assert.Equal(64, Create(Path.Combine(_directory, "Missing.json")).IconSize);
    }

    [Fact]
    public void OutOfRangeValueInSettingsFileIsClamped()
    {
        Assert.Equal(96, Create(SettingsFile("{\"IconSize\":500}")).IconSize);
        Assert.Equal(32, Create(SettingsFile("{\"IconSize\":-1}")).IconSize);
    }
}

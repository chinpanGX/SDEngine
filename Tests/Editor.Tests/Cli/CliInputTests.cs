using System.Text.Json.Nodes;
using SDEngine.Editor.Core.Assets;
using Xunit;

namespace SDEngine.Editor.Tests.Cli;

// input のグループ。同じ設定を 2 つ作り、片方を Editor.Cli、もう片方を InputManagerAssetCommands で書いて、バイト列を比べる。
public sealed class CliInputTests : IDisposable
{
    private const string DefaultPath = "Assets/Settings/InputManager.asset";
    private const string ExpectedPath = "Assets/expected.asset";

    private readonly CliTestHost _host = new();

    public CliInputTests()
    {
        foreach (var path in new[] { DefaultPath, ExpectedPath })
        {
            var document = new InputManagerAssetDocument(_host.PathOf(path));
            // 既定と違う値を入れておき、list が既定の値を返すだけでないことを確かめる。
            InputManagerAssetCommands.SetAxis(document, 1, "Change Gravity", a => a with { Gravity = 7.5f, Invert = true }).Do();
            document.Save();
        }
    }

    public void Dispose()
    {
        _host.Dispose();
    }

    [Fact]
    public void CreateWritesDefaultAxesAndMeta()
    {
        File.Delete(_host.PathOf(DefaultPath));
        var result = _host.Run("input", "create", "Assets/Settings");
        Assert.True(result.ExitCode == 0, result.Error);
        Assert.Equal(DefaultPath, JsonNode.Parse(result.Output)!["path"]!.GetValue<string>());
        Assert.True(File.Exists(_host.PathOf(DefaultPath + ".meta")));
        new InputManagerAssetDocument(_host.PathOf(ExpectedPath)).Save();
        AssertSameBytes();
    }

    [Fact]
    public void ListMatchesAsset()
    {
        var result = _host.Run("input", "list");
        Assert.True(result.ExitCode == 0, result.Error);
        var axes = JsonNode.Parse(result.Output)!["axes"]!.AsArray();
        var document = InputManagerAssetSerializer.ReadFile(_host.PathOf(DefaultPath));
        Assert.Equal(document.Axes.Count, axes.Count);
        for (var i = 0; i < axes.Count; i++)
        {
            var json = axes[i]!;
            var axis = document.Axes[i];
            Assert.Equal(i, json["index"]!.GetValue<int>());
            Assert.Equal(axis.Name, json["m_Name"]!.GetValue<string>());
            Assert.Equal(axis.NegativeButton, json["negativeButton"]!.GetValue<string>());
            Assert.Equal(axis.PositiveButton, json["positiveButton"]!.GetValue<string>());
            Assert.Equal(axis.AltNegativeButton, json["altNegativeButton"]!.GetValue<string>());
            Assert.Equal(axis.AltPositiveButton, json["altPositiveButton"]!.GetValue<string>());
            Assert.Equal(axis.DescriptiveName, json["descriptiveName"]!.GetValue<string>());
            Assert.Equal(axis.DescriptiveNegativeName, json["descriptiveNegativeName"]!.GetValue<string>());
            Assert.Equal(axis.Gravity, json["gravity"]!.GetValue<float>());
            Assert.Equal(axis.Dead, json["dead"]!.GetValue<float>());
            Assert.Equal(axis.Sensitivity, json["sensitivity"]!.GetValue<float>());
            Assert.Equal(axis.Snap, json["snap"]!.GetValue<bool>());
            Assert.Equal(axis.Invert, json["invert"]!.GetValue<bool>());
            Assert.Equal(axis.Type, json["type"]!.GetValue<int>());
            Assert.Equal(axis.Axis, json["axis"]!.GetValue<int>());
            Assert.Equal(axis.JoyNum, json["joyNum"]!.GetValue<int>());
        }
        Assert.Equal(7.5f, axes[1]!["gravity"]!.GetValue<float>());
    }

    [Fact]
    public void SetMatchesInspector()
    {
        Run("input", "set", DefaultPath, "2.negativeButton", "left ctrl");
        Run("input", "set", "2.gravity", "0.25");
        Run("input", "set", "0.snap", "false");
        Run("input", "set", "0.joyNum", "3");
        Edit(d => InputManagerAssetCommands.SetAxis(d, 2, "Change Negative Button", a => a with { NegativeButton = "left ctrl" }).Do());
        Edit(d => InputManagerAssetCommands.SetAxis(d, 2, "Change Gravity", a => a with { Gravity = 0.25f }).Do());
        Edit(d => InputManagerAssetCommands.SetAxis(d, 0, "Change Snap", a => a with { Snap = false }).Do());
        Edit(d => InputManagerAssetCommands.SetAxis(d, 0, "Change Joy Num", a => a with { JoyNum = 3 }).Do());
        AssertSameBytes();
    }

    [Fact]
    public void AddMatchesInspector()
    {
        Run("input", "add", DefaultPath, "--name", "Dash");
        Run("input", "add");
        Edit(d => InputManagerAssetCommands.Set(d, "Add Axis", axes => [.. axes, new InputAxis { Name = "Dash" }]).Do());
        Edit(d => InputManagerAssetCommands.Set(d, "Add Axis", axes => [.. axes, new InputAxis()]).Do());
        AssertSameBytes();
        var last = InputManagerAssetSerializer.ReadFile(_host.PathOf(DefaultPath)).Axes[^1];
        Assert.Equal(new InputAxis(), last);
    }

    [Fact]
    public void RemoveMatchesInspector()
    {
        Run("input", "remove", DefaultPath, "1");
        Run("input", "remove", "0");
        Edit(d => InputManagerAssetCommands.Remove(d, 1).Do());
        Edit(d => InputManagerAssetCommands.Remove(d, 0).Do());
        AssertSameBytes();
    }

    [Theory]
    [InlineData("set", "999.gravity", "1")]
    [InlineData("set", "-1.gravity", "1")]
    [InlineData("set", "x.gravity", "1")]
    [InlineData("set", "0.nothing", "1")]
    [InlineData("set", "0.gravity", "abc")]
    [InlineData("set", "0.snap", "2")]
    [InlineData("set", "0.type", "1.5")]
    [InlineData("set", "0.type", "3")]
    [InlineData("set", "0.joyNum", "-1")]
    [InlineData("remove", "999")]
    [InlineData("remove", "abc")]
    public void InvalidInputFailsWithoutWriting(params string[] args)
    {
        var before = File.ReadAllBytes(_host.PathOf(DefaultPath));
        var result = _host.Run(["input", .. args]);
        Assert.Equal(1, result.ExitCode);
        Assert.NotEmpty(result.Error);
        Assert.Equal(before, File.ReadAllBytes(_host.PathOf(DefaultPath)));
    }

    [Fact]
    public void BrokenAssetFailsWithExitCodeOne()
    {
        File.WriteAllText(_host.PathOf(DefaultPath), "%YAML 1.1\n--- !u!13 &1\nOther:\n  a: 1\n");
        Assert.Equal(1, _host.Run("input", "list").ExitCode);
    }

    private void Run(params string[] args)
    {
        var result = _host.Run(args);
        Assert.True(result.ExitCode == 0, result.Error);
    }

    private void Edit(Action<InputManagerAssetDocument> change)
    {
        var document = InputManagerAssetSerializer.ReadFile(_host.PathOf(ExpectedPath));
        change(document);
        document.Save();
    }

    private void AssertSameBytes()
    {
        Assert.Equal(File.ReadAllBytes(_host.PathOf(ExpectedPath)), File.ReadAllBytes(_host.PathOf(DefaultPath)));
    }
}

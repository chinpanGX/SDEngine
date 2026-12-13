using System.Text.Json.Nodes;
using SDEngine.Editor.Core.Assets;
using Xunit;

namespace SDEngine.Editor.Tests.Cli;

// rpasset のグループ。同じ Asset を 2 つ作り、片方を Editor.Cli、もう片方を RenderPipelineAssetCommands で書いて、バイト列を比べる。
public sealed class CliRpAssetTests : IDisposable
{
    private const string ActualPath = "Assets/Actual/Pipeline.renderpipeline";
    private const string ExpectedPath = "Assets/Expected/Pipeline.renderpipeline";
    private const string ProfileGuid = "0123456789abcdef0123456789abcdef";

    private readonly CliTestHost _host = new();

    public CliRpAssetTests()
    {
        // m_Name はファイルの名前から書くので、同じ名前のファイルを別のフォルダに作る。
        foreach (var path in new[] { ActualPath, ExpectedPath })
        {
            Directory.CreateDirectory(Path.GetDirectoryName(_host.PathOf(path))!);
            // 既定と違う値を入れておき、list が既定の値を返すだけでないことを確かめる。
            var values = new RenderPipelineAssetValues { Hdr = false, HdrOutput = 1, ShadowMaxDistance = 80.0f, LutSize = 64 };
            new RenderPipelineAssetDocument(_host.PathOf(path), values).Save();
        }
    }

    public void Dispose()
    {
        _host.Dispose();
    }

    [Fact]
    public void ListReturnsValues()
    {
        var result = _host.Run("rpasset", "list", ActualPath);
        Assert.True(result.ExitCode == 0, result.Error);
        var json = JsonNode.Parse(result.Output)!;
        Assert.Equal(ActualPath, json["path"]!.GetValue<string>());
        var values = json["values"]!;
        Assert.Equal("Deferred", values["renderingPath"]!.GetValue<string>());
        Assert.True(values["depthPriming"]!.GetValue<bool>());
        Assert.False(values["hdr"]!.GetValue<bool>());
        Assert.Equal("HDR10", values["hdrOutput"]!.GetValue<string>());
        Assert.Equal(1.0f, values["renderScale"]!.GetValue<float>());
        Assert.Equal(80.0f, values["shadowMaxDistance"]!.GetValue<float>());
        Assert.Equal(4, values["shadowCascadeCount"]!.GetValue<int>());
        Assert.Equal(2048, values["shadowResolution"]!.GetValue<int>());
        Assert.Equal("High Dynamic Range", values["gradingMode"]!.GetValue<string>());
        Assert.Equal(64, values["lutSize"]!.GetValue<int>());
        Assert.Null(values["defaultVolumeProfile"]);
        Assert.False(values["toonReceiveSsao"]!.GetValue<bool>());
        Assert.False(values["toonReceiveSsr"]!.GetValue<bool>());
        Assert.Equal(["DLSS", "FSR", "XeSS", "TAAU"], values["upscalerPriority"]!.AsArray().Select(n => n!.GetValue<string>()));
    }

    public static TheoryData<string, string> SetCases => new()
    {
        { "renderScale", "1.5" },
        { "shadowCascadeCount", "2" },
        { "shadowResolution", "4096" },
        { "hdr", "true" },
        { "toonReceiveSsr", "true" },
        { "hdrOutput", "\"scRGB\"" },
        { "gradingMode", "\"Low Dynamic Range\"" },
        { "defaultVolumeProfile", $$"""{"guid":"{{ProfileGuid}}","fileId":11400000}""" },
    };

    [Theory]
    [MemberData(nameof(SetCases))]
    public void SetNumberBoolEnumProfileMatchCommands(string name, string value)
    {
        var result = _host.Run("rpasset", "set", ActualPath, name, value);
        Assert.True(result.ExitCode == 0, result.Error);
        Assert.True(JsonNode.DeepEquals(JsonNode.Parse(value), JsonNode.Parse(result.Output)!["values"]![name]), result.Output);

        var document = RenderPipelineAssetSerializer.ReadFile(_host.PathOf(ExpectedPath));
        RenderPipelineAssetCommands.Set(document, name, Expected(name)).Do();
        document.Save();
        CliTestHost.AssertSameBytes(_host.PathOf(ExpectedPath), _host.PathOf(ActualPath));
    }

    [Fact]
    public void SetProfileNullClearsReference()
    {
        Assert.Equal(0, _host.Run("rpasset", "set", ActualPath, "defaultVolumeProfile", $$"""{"guid":"{{ProfileGuid}}","fileId":1}""").ExitCode);
        var result = _host.Run("rpasset", "set", ActualPath, "defaultVolumeProfile", "null");
        Assert.True(result.ExitCode == 0, result.Error);
        CliTestHost.AssertSameBytes(_host.PathOf(ExpectedPath), _host.PathOf(ActualPath));
    }

    [Theory]
    [InlineData("noSuchName", "1")]
    [InlineData("upscalerPriority", "[\"TAAU\"]")]
    [InlineData("hdr", "1")]
    [InlineData("hdr", "\"true\"")]
    [InlineData("hdrOutput", "\"HDR11\"")]
    [InlineData("hdrOutput", "1")]
    [InlineData("renderScale", "\"x\"")]
    [InlineData("renderScale", "5")]
    [InlineData("shadowResolution", "1000")]
    [InlineData("lutSize", "32.5")]
    [InlineData("defaultVolumeProfile", "\"abc\"")]
    [InlineData("defaultVolumeProfile", "{\"guid\":\"abc\"}")]
    [InlineData("hdr", "not json")]
    public void BadNameOrValueReturnsOne(string name, string value)
    {
        var before = CliTestHost.Hash(_host.PathOf(ActualPath));
        var result = _host.Run("rpasset", "set", ActualPath, name, value);
        Assert.Equal(1, result.ExitCode);
        Assert.Equal(before, CliTestHost.Hash(_host.PathOf(ActualPath)));
    }

    [Fact]
    public void MissingAssetReturnsOne()
    {
        Assert.Equal(1, _host.Run("rpasset", "list", "Assets/none.renderpipeline").ExitCode);
    }

    // CLI に渡した値と同じ書き換え（Inspector の行と同じ形）。
    private static Func<RenderPipelineAssetValues, RenderPipelineAssetValues> Expected(string name) => name switch
    {
        "renderScale" => v => v with { RenderScale = 1.5f },
        "shadowCascadeCount" => v => v with { ShadowCascadeCount = 2 },
        "shadowResolution" => v => v with { ShadowResolution = 4096 },
        "hdr" => v => v with { Hdr = true },
        "toonReceiveSsr" => v => v with { ToonReceiveSsr = true },
        "hdrOutput" => v => v with { HdrOutput = 2 },
        "gradingMode" => v => v with { GradingMode = 0 },
        _ => v => v with { DefaultVolumeProfile = new RenderPipelineAssetReference(11400000, ProfileGuid) },
    };
}

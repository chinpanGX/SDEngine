using System.Text.Json.Nodes;
using SDEngine.Editor.Core.Assets;
using SDEngine.Editor.Core.Inspector.Material;
using Xunit;

namespace SDEngine.Editor.Tests.Cli;

// material のグループ。同じ .mat を 2 つ作り、片方を Editor.Cli、もう片方を MaterialDocument で書いて、バイト列を比べる。
public sealed class CliMaterialTests : IDisposable
{
    private const string ActualPath = "Assets/actual.mat";
    private const string ExpectedPath = "Assets/expected.mat";
    private const string TextureGuid = "0123456789abcdef0123456789abcdef";

    private readonly CliTestHost _host = new();

    public CliMaterialTests()
    {
        foreach (var path in new[] { ActualPath, ExpectedPath })
        {
            var document = MaterialDocument.CreateLit("M", _host.PathOf(path));
            // 既定と違う値を入れておき、list と null の set が既定の値を返すだけでないことを確かめる。
            document.SetTexture(LitMaterialProperties.EmissionMap, new MaterialTexture(TextureGuid, 2800000));
            document.SetFloat(LitMaterialProperties.Smoothness, 0.25f);
            document.Save();
        }
    }

    public void Dispose()
    {
        _host.Dispose();
    }

    [Fact]
    public void ListReturnsProperties()
    {
        var result = _host.Run("material", "list", ActualPath);
        Assert.True(result.ExitCode == 0, result.Error);
        var json = JsonNode.Parse(result.Output)!;
        Assert.Equal("Lit", json["shader"]!.GetValue<string>());
        var properties = json["properties"]!.AsArray().ToDictionary(p => p!["name"]!.GetValue<string>());
        var document = MaterialSerializer.Load(_host.PathOf(ActualPath));
        var expectedNames = LitMaterialProperties.TextureNames
            .Concat(LitMaterialProperties.FloatDefaults.Keys)
            .Concat(LitMaterialProperties.ColorDefaults.Keys);
        Assert.Equal(expectedNames.Order(StringComparer.Ordinal), properties.Keys.Order(StringComparer.Ordinal));
        foreach (var name in LitMaterialProperties.FloatDefaults.Keys)
        {
            Assert.Equal("float", properties[name]!["type"]!.GetValue<string>());
            Assert.Equal(document.GetFloat(name), properties[name]!["value"]!.GetValue<float>());
        }
        foreach (var name in LitMaterialProperties.ColorDefaults.Keys)
        {
            var color = document.GetColor(name);
            Assert.Equal("color", properties[name]!["type"]!.GetValue<string>());
            Assert.Equal([color.R, color.G, color.B, color.A], properties[name]!["value"]!.AsArray().Select(v => v!.GetValue<float>()));
        }
        foreach (var name in LitMaterialProperties.TextureNames)
        {
            var texture = document.GetTexture(name);
            var value = properties[name]!["value"];
            Assert.Equal("texture", properties[name]!["type"]!.GetValue<string>());
            if (texture.IsNone)
            {
                Assert.Null(value);
            }
            else
            {
                Assert.Equal(texture.Guid, value!["guid"]!.GetValue<string>());
                Assert.Equal(texture.FileId, value["fileId"]!.GetValue<long>());
            }
        }
        Assert.Equal(0.25f, properties[LitMaterialProperties.Smoothness]!["value"]!.GetValue<float>());
        Assert.Equal(TextureGuid, properties[LitMaterialProperties.EmissionMap]!["value"]!["guid"]!.GetValue<string>());
    }

    [Theory]
    [InlineData(LitMaterialProperties.Metallic, "0.5")]
    [InlineData(LitMaterialProperties.BaseColor, "[1,0,0,1]")]
    [InlineData(LitMaterialProperties.EmissionMap, "null")]
    [InlineData(LitMaterialProperties.BaseMap, "{\"guid\":\"" + TextureGuid + "\",\"fileId\":2800000}")]
    public void SetMatchesMaterialDocument(string property, string value)
    {
        var result = _host.Run("material", "set", ActualPath, property, value);
        Assert.True(result.ExitCode == 0, result.Error);

        var document = MaterialSerializer.Load(_host.PathOf(ExpectedPath));
        ApplyDirect(document, property);
        document.Save();
        CliTestHost.AssertSameBytes(_host.PathOf(ExpectedPath), _host.PathOf(ActualPath));
    }

    [Fact]
    public void SetWithOutLeavesSource()
    {
        var before = CliTestHost.Hash(_host.PathOf(ActualPath));
        var result = _host.Run("material", "set", ActualPath, LitMaterialProperties.Metallic, "0.5", "--out", "Assets/out.mat");
        Assert.True(result.ExitCode == 0, result.Error);
        Assert.Equal(before, CliTestHost.Hash(_host.PathOf(ActualPath)));

        var document = MaterialSerializer.Load(_host.PathOf(ExpectedPath));
        ApplyDirect(document, LitMaterialProperties.Metallic);
        document.Save();
        CliTestHost.AssertSameBytes(_host.PathOf(ExpectedPath), _host.PathOf("Assets/out.mat"));
    }

    [Theory]
    [InlineData("_NoSuchProperty", "0.5")]
    [InlineData(LitMaterialProperties.Metallic, "[1,0,0,1]")]
    [InlineData(LitMaterialProperties.Metallic, "\"0.5\"")]
    [InlineData(LitMaterialProperties.BaseColor, "0.5")]
    [InlineData(LitMaterialProperties.BaseColor, "[1,0,0]")]
    [InlineData(LitMaterialProperties.BaseMap, "0.5")]
    [InlineData(LitMaterialProperties.BaseMap, "{\"guid\":\"xyz\",\"fileId\":1}")]
    [InlineData(LitMaterialProperties.BaseMap, "{\"guid\":\"" + TextureGuid + "\"}")]
    [InlineData(LitMaterialProperties.Metallic, "not json")]
    public void BadPropertyOrValueReturnsOne(string property, string value)
    {
        var before = CliTestHost.Hash(_host.PathOf(ActualPath));
        var result = _host.Run("material", "set", ActualPath, property, value);
        Assert.Equal(1, result.ExitCode);
        Assert.Equal(before, CliTestHost.Hash(_host.PathOf(ActualPath)));
    }

    [Fact]
    public void MissingMaterialReturnsOne()
    {
        Assert.Equal(1, _host.Run("material", "list", "Assets/none.mat").ExitCode);
    }

    // Theory の値と同じ操作を MaterialDocument で行う。
    private static void ApplyDirect(MaterialDocument document, string property)
    {
        switch (property)
        {
            case LitMaterialProperties.Metallic:
                document.SetFloat(property, 0.5f);
                break;
            case LitMaterialProperties.BaseColor:
                document.SetColor(property, new MaterialColor(1, 0, 0, 1));
                break;
            case LitMaterialProperties.EmissionMap:
                document.SetTexture(property, MaterialTexture.None);
                break;
            default:
                document.SetTexture(property, new MaterialTexture(TextureGuid, 2800000));
                break;
        }
    }
}

using System.Text.Json.Nodes;
using SDEngine.Editor.Core.Protocol;
using SDEngine.Tools.ProtocolGen;
using Xunit;

namespace SDEngine.Editor.Tests;

// 内蔵アセットの GUID の C# への生成。リポジトリの生成物は Editor/Editor.Core/Protocol/。
public class BuiltinAssetsGeneratorTests
{
    private const string UpdateHint = "Tools/sd.ps1 protocol を実行して、書き直したファイルをコミットする";

    private const string Sample = """
        {"builtinAssets": {"guid": "00112233445566778899aabbccddeeff", "assets": [
          {"name": "Box", "kind": "Mesh", "fileID": 7},
          {"name": "Paint", "kind": "Material", "fileID": -9}]}}
        """;

    [Fact]
    public void CommittedSchema_GeneratesTheCommittedConstants()
    {
        var generated = BuiltinAssetsGenerator.Generate(RepoFile.Read("Editor/Editor.Core/Protocol/schema.json"));
        var committed = RepoFile.Read("Editor/Editor.Core/Protocol/Generated/BuiltinAssets.g.cs");
        Assert.True(generated == committed,
            $"リポジトリの schema.json から生成した C# が、Protocol/Generated/BuiltinAssets.g.cs と違う。{UpdateHint}");
    }

    [Fact]
    public void CommittedConstants_AreTheGuidAndFileIdsOfTheCommittedSchema()
    {
        var section = JsonNode.Parse(RepoFile.Read("Editor/Editor.Core/Protocol/schema.json"))!["builtinAssets"]!;
        Assert.Equal(BuiltinAssets.Guid, section["guid"]!.GetValue<string>());

        var references = new Dictionary<string, AssetRef>
        {
            ["Cube"] = BuiltinAssets.Cube,
            ["Sphere"] = BuiltinAssets.Sphere,
            ["Plane"] = BuiltinAssets.Plane,
            ["DefaultMaterial"] = BuiltinAssets.DefaultMaterial,
            ["LitShader"] = BuiltinAssets.LitShader,
            ["DefaultFont"] = BuiltinAssets.DefaultFont,
            ["RoundedRect"] = BuiltinAssets.RoundedRect,
            ["DefaultParticleMaterial"] = BuiltinAssets.DefaultParticleMaterial,
            ["DefaultParticle"] = BuiltinAssets.DefaultParticle,
        };
        var assets = section["assets"]!.AsArray();
        Assert.Equal(references.Count, assets.Count);
        foreach (var asset in assets)
        {
            var reference = references[asset!["name"]!.GetValue<string>()];
            Assert.Equal(BuiltinAssets.Guid, reference.Guid);
            Assert.Equal(asset["fileID"]!.GetValue<long>(), reference.FileId);
        }
    }

    [Fact]
    public void AssetRef_ToJson_UsesTheGuidAndFileIdKeys()
    {
        var json = BuiltinAssets.Cube.ToJson();
        Assert.Equal(BuiltinAssets.Guid, json["guid"]!.GetValue<string>());
        Assert.Equal(BuiltinAssets.Cube.FileId, json["fileID"]!.GetValue<long>());
    }

    [Fact]
    public void Sample_GeneratesOneConstantPerAsset_WithLfAndNoBom()
    {
        var generated = BuiltinAssetsGenerator.Generate(Sample);
        Assert.Contains("public const string Guid = \"00112233445566778899aabbccddeeff\";", generated);
        Assert.Contains("public static readonly AssetRef Box = new(Guid, 7);", generated);
        Assert.Contains("public static readonly AssetRef Paint = new(Guid, -9);", generated);
        Assert.Equal(generated, BuiltinAssetsGenerator.Generate(Sample));
        Assert.DoesNotContain('\r', generated);
        Assert.EndsWith("\n", generated);
        Assert.NotEqual('﻿', generated[0]);
    }

    [Theory]
    [InlineData("""{"components": []}""")]
    [InlineData("""{"builtinAssets": {"assets": []}}""")]
    [InlineData("""{"builtinAssets": {"guid": "NOT-A-GUID", "assets": []}}""")]
    [InlineData("""{"builtinAssets": {"guid": "00112233445566778899aabbccddeeff"}}""")]
    [InlineData("""{"builtinAssets": {"guid": "00112233445566778899aabbccddeeff", "assets": [{"name": "A", "kind": "Mesh"}]}}""")]
    [InlineData("""{"builtinAssets": {"guid": "00112233445566778899aabbccddeeff", "assets": [{"name": "1bad", "kind": "Mesh", "fileID": 1}]}}""")]
    [InlineData("""{"builtinAssets": {"guid": "00112233445566778899aabbccddeeff", "assets": [{"name": "Guid", "kind": "Mesh", "fileID": 1}]}}""")]
    [InlineData("""{"builtinAssets": {"guid": "00112233445566778899aabbccddeeff", "assets": [{"name": "A", "kind": "Mesh", "fileID": 1}, {"name": "A", "kind": "Mesh", "fileID": 2}]}}""")]
    public void Generate_OfAMalformedSection_Throws(string json)
    {
        Assert.Throws<InvalidDataException>(() => BuiltinAssetsGenerator.Generate(json));
    }
}

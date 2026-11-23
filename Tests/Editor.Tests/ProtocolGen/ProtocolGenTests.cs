using SDEngine.Tools.ProtocolGen;
using Xunit;

namespace SDEngine.Editor.Tests;

// 生成の結果（FR-EDT-02）。見本と期待値は Tests/Data/Protocol/、リポジトリの生成物は Editor/Editor.Core/Protocol/（D-EDT-20）。
public class ProtocolGenTests
{
    private const string UpdateHint = "Tools/sd.ps1 protocol を実行して、書き直したファイルをコミットする（D-EDT-20）";

    [Fact]
    public void SampleProtocol_GeneratesExpectedRecords()
    {
        var generated = ProtocolGenerator.Generate(RepoFile.ReadTestData("protocol_sample.json"));
        Assert.Equal(RepoFile.ReadTestData("protocol_sample.expected.g.cs"), generated);
    }

    [Fact]
    public void CommittedProtocol_GeneratesTheCommittedRecords()
    {
        var generated = ProtocolGenerator.Generate(RepoFile.Read("Editor/Editor.Core/Protocol/protocol.json"));
        var committed = RepoFile.Read("Editor/Editor.Core/Protocol/Generated/Protocol.g.cs");
        Assert.True(generated == committed,
            $"リポジトリの protocol.json から生成した C# が、Protocol/Generated/Protocol.g.cs と違う。{UpdateHint}");
    }

    [Fact]
    public void Generate_IsDeterministic_AndUsesLfWithoutBom()
    {
        var json = RepoFile.ReadTestData("protocol_sample.json");
        var first = ProtocolGenerator.Generate(json);
        Assert.Equal(first, ProtocolGenerator.Generate(json));
        Assert.DoesNotContain('\r', first);
        Assert.EndsWith("\n", first);
        Assert.NotEqual('﻿', first[0]);
    }

    [Fact]
    public void Generate_WithoutMessages_StillWritesTheProtocolHash()
    {
        var generated = ProtocolGenerator.Generate("""{"protocolHash": "00000000000000ff", "messages": [], "enums": []}""");
        Assert.Contains("\"00000000000000ff\"", generated);
    }

    // 型情報を広げた分（FR-EDT-03。D-ENG-70）
    [Fact]
    public void Int64ListStructAndJsonFields_AreGeneratedAsLongListRecordAndJsonNode()
    {
        const string json = """
            {"protocolHash": "00", "enums": [], "structs": [
               {"name": "Item", "fields": [
                 {"name": "label", "ftype": "string", "default": "", "meta": {}},
                 {"name": "payload", "ftype": "json", "default": null, "meta": {}}]}],
             "messages": [
               {"type": "Bag", "kind": "evt", "fields": [
                 {"name": "digest", "ftype": "int64", "default": 0, "meta": {}},
                 {"name": "numbers", "ftype": "list", "default": [], "meta": {},
                  "element": {"name": "", "ftype": "int", "default": 0, "meta": {}}},
                 {"name": "items", "ftype": "list", "default": [], "meta": {},
                  "element": {"name": "", "ftype": "struct", "struct": "Item", "default": {}, "meta": {}}},
                 {"name": "first", "ftype": "struct", "struct": "Item", "default": {}, "meta": {}},
                 {"name": "extra", "ftype": "json", "default": {}, "meta": {}}]}]}
            """;
        var generated = ProtocolGenerator.Generate(json);
        Assert.Contains("public sealed record Item\n{", generated);
        Assert.Contains("public JsonNode? Payload { get; init; }", generated);
        Assert.Contains("public long Digest { get; init; } = 0;", generated);
        Assert.Contains("public IReadOnlyList<int> Numbers { get; init; } = [];", generated);
        Assert.Contains("public IReadOnlyList<Item> Items { get; init; } = [];", generated);
        Assert.Contains("public Item First { get; init; } = new();", generated);
        Assert.Contains("public JsonNode? Extra { get; init; }", generated);
        // 構造体の record は、メッセージより前に書く（読む人が先に型を見る）。
        Assert.True(generated.IndexOf("record Item", StringComparison.Ordinal) < generated.IndexOf("record Bag", StringComparison.Ordinal));
    }

    [Fact]
    public void Generate_OfAStructThatIsNotListed_Throws()
    {
        const string json = """
            {"protocolHash": "00", "enums": [], "structs": [], "messages": [
              {"type": "Bad", "kind": "evt", "fields": [
                {"name": "item", "ftype": "struct", "struct": "Missing", "default": {}, "meta": {}}]}]}
            """;
        Assert.Throws<InvalidDataException>(() => ProtocolGenerator.Generate(json));
    }

    [Fact]
    public void Generate_OfAListWithoutAnElement_Throws()
    {
        const string json = """
            {"protocolHash": "00", "enums": [], "messages": [
              {"type": "Bad", "kind": "evt", "fields": [{"name": "items", "ftype": "list", "default": [], "meta": {}}]}]}
            """;
        Assert.Throws<InvalidDataException>(() => ProtocolGenerator.Generate(json));
    }

    [Fact]
    public void Generate_OfAnUnknownFieldType_Throws()
    {
        const string json = """
            {"protocolHash": "00", "enums": [], "messages": [
              {"type": "Bad", "kind": "cmd", "fields": [{"name": "x", "ftype": "mystery", "default": 0, "meta": {}}]}]}
            """;
        Assert.Throws<InvalidDataException>(() => ProtocolGenerator.Generate(json));
    }
}

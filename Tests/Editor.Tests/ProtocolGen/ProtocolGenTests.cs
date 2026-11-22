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

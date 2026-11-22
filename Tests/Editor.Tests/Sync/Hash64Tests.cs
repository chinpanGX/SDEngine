using System.Globalization;
using System.Text.Json.Nodes;
using SDEngine.Editor.Core.Sync;
using Xunit;

namespace SDEngine.Editor.Tests;

/// <summary>C++ の Hash64Tests.cpp と同じ共有のテスト用データ（Tests/Data/Protocol/hash64_vectors.json）を読む（D-TST-09）。</summary>
public class Hash64Tests
{
    private static JsonObject ReadVectors()
    {
        return JsonNode.Parse(RepoFile.ReadTestData("hash64_vectors.json"))!.AsObject();
    }

    [Fact]
    public void Hash64_MatchesSharedVectors()
    {
        var vectors = ReadVectors()["hash64"]!.AsArray();
        Assert.True(vectors.Count >= 5);
        foreach (var vector in vectors)
        {
            var bytes = Convert.FromHexString(vector!["bytes"]!.GetValue<string>());
            Assert.Equal(vector["hash64"]!.GetValue<string>(), Hash64.Format(Hash64.Compute(bytes)));
        }
    }

    [Fact]
    public void Mix64_MatchesSharedVectors()
    {
        var vectors = ReadVectors()["mix64"]!.AsArray();
        Assert.True(vectors.Count >= 3);
        foreach (var vector in vectors)
        {
            var input = ulong.Parse(vector!["input"]!.GetValue<string>(), NumberStyles.HexNumber, CultureInfo.InvariantCulture);
            Assert.Equal(vector["mix64"]!.GetValue<string>(), Hash64.Format(Hash64.Mix64(input)));
        }
    }

    [Fact]
    public void Hash64_OfAString_IsTheHashOfItsUtf8Bytes()
    {
        Assert.Equal(Hash64.Compute("foobar"u8), Hash64.Compute("foobar"));
        Assert.Equal("0000000000000001", Hash64.Format(1));
    }
}

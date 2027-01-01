using System.Globalization;
using System.Text.Json;
using System.Text.Json.Nodes;
using SDEngine.Editor.Core.Protocol;
using Xunit;

namespace SDEngine.Editor.Tests.Protocol;

// 見本は C++ のテストと共有する（Tests/Data/Protocol/）。
public class MessageRoundTripTests
{
    public static TheoryData<string, string> SharedSamples()
    {
        var data = new TheoryData<string, string>();
        var directory = Path.Combine(RepoFile.Root, "Tests", "Data", "Protocol", "messages");
        foreach (var path in Directory.GetFiles(directory, "*.json").Order(StringComparer.Ordinal))
        {
            data.Add(Path.GetFileNameWithoutExtension(path), File.ReadAllText(path));
        }
        return data;
    }

    [Theory]
    [MemberData(nameof(SharedSamples))]
    public void SampleMessage_RoundTripsToSameJson(string name, string json)
    {
        var envelope = Envelope.Parse(json);
        Assert.True(JsonNode.DeepEquals(JsonNode.Parse(json), JsonNode.Parse(envelope.ToJson())), name);
    }

    [Fact]
    public void Parse_IgnoresUnknownFields()
    {
        var envelope = Envelope.Parse("""{"kind":"evt","type":"X","body":{},"future":[1,2,3]}""");
        Assert.DoesNotContain("future", envelope.ToJson());
    }

    [Theory]
    [InlineData("{", EnvelopeError.InvalidJson)]
    [InlineData("[1]", EnvelopeError.NotAnObject)]
    [InlineData("""{"type":"X","body":{}}""", EnvelopeError.MissingField)]
    [InlineData("""{"kind":"evt","body":{}}""", EnvelopeError.MissingField)]
    [InlineData("""{"kind":"evt","type":"X"}""", EnvelopeError.MissingField)]
    [InlineData("""{"kind":"zzz","type":"X","body":{}}""", EnvelopeError.UnknownKind)]
    [InlineData("""{"kind":"evt","type":5,"body":{}}""", EnvelopeError.BadFieldType)]
    [InlineData("""{"kind":"evt","type":"X","body":[]}""", EnvelopeError.BadFieldType)]
    [InlineData("""{"kind":"cmd","type":"X","seq":"1","body":{}}""", EnvelopeError.BadFieldType)]
    [InlineData("""{"kind":"rsp","type":"X","ok":1,"body":{}}""", EnvelopeError.BadFieldType)]
    [InlineData("""{"kind":"evt","kind":"cmd","type":"X","body":{}}""", EnvelopeError.InvalidJson)]
    [InlineData("""{"kind":"evt","type":"X","body":{},"body":{}}""", EnvelopeError.InvalidJson)]
    public void Parse_BrokenOrIncompleteMessage_Throws(string json, EnvelopeError expected)
    {
        var exception = Assert.Throws<EnvelopeException>(() => Envelope.Parse(json));
        Assert.Equal(expected, exception.Error);
    }

    [Fact]
    public void Parse_ReadsKindsAndOptionalFields()
    {
        var command = Envelope.Parse("""{"kind":"cmd","type":"X","epoch":3,"seq":17,"body":{"a":1}}""");
        Assert.Equal(EnvelopeKind.Command, command.Kind);
        Assert.Equal(3, command.Epoch);
        Assert.Equal(17, command.Seq);
        Assert.Null(command.Corr);

        var response = Envelope.Parse("""{"kind":"rsp","type":"X","corr":9,"ok":false,"error":{"code":"E"},"body":{}}""");
        Assert.Equal(EnvelopeKind.Response, response.Kind);
        Assert.Equal(9, response.Corr);
        Assert.False(response.Ok);
        Assert.Equal("E", response.Error!["code"]!.GetValue<string>());
    }

    [Fact]
    public void GeneratedMessages_AreReadFromTheSharedSamples_AndWrittenBack()
    {
        var hello = Envelope.Parse(RepoFile.ReadTestData(Path.Combine("messages", "Hello.json"))).ReadBody<Hello>();
        Assert.Equal("0123456789abcdef", hello.ProtocolHash);
        Assert.Equal(4242, hello.Pid);
        Assert.Equal("initializing", hello.Phase);

        var reject = Envelope.Parse(RepoFile.ReadTestData(Path.Combine("messages", "HelloReject.json")))
            .ReadBody<HelloReject>();
        Assert.Equal(HelloRejectCode.SchemaMismatch, reject.Code);

        var written = Envelope.Create(EnvelopeKind.Event, Hello.MessageType, hello);
        Assert.Equal("evt", Envelope.KindToString(written.Kind));
        Assert.Equal("0123456789abcdef", written.Body["protocolHash"]!.GetValue<string>());
        Assert.Equal(hello, written.ReadBody<Hello>());
    }

    // 見本の本文の項目名が、生成した型とずれていないことを見る。封筒の往復だけでは、ずれても通る。
    [Fact]
    public void AudioMessages_AreReadFromTheSharedSamples_AndWrittenBackToTheSameBody()
    {
        CheckBodyRoundTrips<SetAudioMute>(SetAudioMute.MessageType);
        CheckBodyRoundTrips<QueryAudioClip>(QueryAudioClip.MessageType);
        CheckBodyRoundTrips<QueryAudioClipResult>(QueryAudioClipResult.MessageType);
        CheckBodyRoundTrips<PlayAudioPreview>(PlayAudioPreview.MessageType);
        CheckBodyRoundTrips<StopAudioPreview>(StopAudioPreview.MessageType);
        CheckBodyRoundTrips<ClearPlayerPrefs>(ClearPlayerPrefs.MessageType);
        CheckBodyRoundTrips<AudioPreviewEnded>(AudioPreviewEnded.MessageType);
        CheckBodyRoundTrips<SubscribeAudioMeters>(SubscribeAudioMeters.MessageType);
        CheckBodyRoundTrips<AudioMeters>(AudioMeters.MessageType);
        CheckBodyRoundTrips<SubscribeAnimatorState>(SubscribeAnimatorState.MessageType);
        CheckBodyRoundTrips<AnimatorStateChanged>(AnimatorStateChanged.MessageType);
        CheckBodyRoundTrips<SetAnimatorParameter>(SetAnimatorParameter.MessageType);
    }

    [Fact]
    public void ParticlePreviewMessages_AreReadFromTheSharedSamples_AndWrittenBackToTheSameBody()
    {
        CheckBodyRoundTrips<ControlParticlePreview>(ControlParticlePreview.MessageType);
        CheckBodyRoundTrips<SetParticlePreviewSpeed>(SetParticlePreviewSpeed.MessageType);
        CheckBodyRoundTrips<ParticlePreviewState>(ParticlePreviewState.MessageType);
    }

    private static void CheckBodyRoundTrips<T>(string type)
        where T : notnull
    {
        var sample = Envelope.Parse(RepoFile.ReadTestData(Path.Combine("messages", type + ".json")));
        Assert.Equal(type, sample.Type);
        var written = Envelope.Create(sample.Kind, type, sample.ReadBody<T>());
        Assert.True(JsonNode.DeepEquals(sample.Body, written.Body), $"{type}: {written.Body.ToJsonString()}");
    }

    [Fact]
    public void ReadBody_UnknownFieldsAreIgnored_AndMissingFieldsKeepTheirDefaults()
    {
        var envelope = Envelope.Parse("""{"kind":"evt","type":"Heartbeat","body":{"n":5,"unknownField":true}}""");
        var heartbeat = envelope.ReadBody<Heartbeat>();
        Assert.Equal(5, heartbeat.N);
        Assert.Equal(0, heartbeat.QueueDepth);
    }

    [Fact]
    public void ReadBody_WrongValueType_Throws()
    {
        var envelope = Envelope.Parse("""{"kind":"evt","type":"Heartbeat","body":{"n":"five"}}""");
        Assert.ThrowsAny<JsonException>(() => envelope.ReadBody<Heartbeat>());
    }

    // float を "G9" で書いた文字列が、ビット列まで一致して読み戻せる。C++ のテストが同じ一覧を読む。
    [Fact]
    public void Floats_WrittenWithNineDigits_RoundTripBitForBit()
    {
        var entries = JsonNode.Parse(RepoFile.ReadTestData("floats.json"))!.AsArray();
        Assert.True(entries.Count > 100);
        foreach (var entry in entries)
        {
            var text = entry!["text"]!.GetValue<string>();
            var expectedBits = int.Parse(entry["bits"]!.GetValue<string>(), NumberStyles.HexNumber, CultureInfo.InvariantCulture);

            var value = float.Parse(text, CultureInfo.InvariantCulture);
            Assert.Equal(expectedBits, BitConverter.SingleToInt32Bits(value));
            Assert.Equal(text, value.ToString("G9", CultureInfo.InvariantCulture));

            var written = JsonSerializer.Serialize(value, ProtocolJson.Options);
            Assert.Equal(text, written);
            Assert.Equal(expectedBits, BitConverter.SingleToInt32Bits(JsonSerializer.Deserialize<float>(written, ProtocolJson.Options)));
        }
    }
}

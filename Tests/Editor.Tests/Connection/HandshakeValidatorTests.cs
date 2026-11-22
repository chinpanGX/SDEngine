using SDEngine.Editor.Core.Connection;
using SDEngine.Editor.Core.Protocol;
using Xunit;

namespace SDEngine.Editor.Tests.Connection;

public class HandshakeValidatorTests
{
    private sealed class FakeSchemaFiles(string protocolHash, string schemaHash) : IHandshakeHashSource
    {
        private string _schemaHash = schemaHash;

        public string ProtocolHash { get; } = protocolHash;

        public int ReadCount { get; private set; }

        public string ReadSchemaHash()
        {
            ++ReadCount;
            return _schemaHash;
        }

        public void ChangeSchemaOnDisk(string schemaHash) => _schemaHash = schemaHash;
    }

    [Theory]
    [InlineData("p1", "s1", "p1", "s1", HandshakeResult.Accepted)]
    [InlineData("p1", "s1", "p2", "s1", HandshakeResult.ProtocolMismatch)]
    [InlineData("p1", "s1", "p1", "s2", HandshakeResult.SchemaMismatch)] // 読み直しても s1 のまま
    [InlineData("p1", "s1", "", "", HandshakeResult.ProtocolMismatch)]
    public void Hello_IsAcceptedOnlyWhenBothHashesMatchExactly(
        string editorProtocol, string editorSchema, string runtimeProtocol, string runtimeSchema,
        HandshakeResult expected)
    {
        var validator = new HandshakeValidator(new FakeSchemaFiles(editorProtocol, editorSchema), "token");
        var hello = new Hello { ProtocolHash = runtimeProtocol, SchemaHash = runtimeSchema, Session = "token" };
        Assert.Equal(expected, validator.Validate(hello));
    }

    [Fact]
    public void SchemaMismatch_IsAccepted_WhenReloadingSchemaJsonMatches()
    {
        var files = new FakeSchemaFiles("p1", "s1");
        var validator = new HandshakeValidator(files, "token");
        files.ChangeSchemaOnDisk("s2"); // ランタイムを作り直した
        Assert.Equal(HandshakeResult.Accepted,
            validator.Validate(new Hello { ProtocolHash = "p1", SchemaHash = "s2", Session = "token" }));
    }

    [Fact]
    public void SchemaJson_IsReloadedOnlyWhenTheSchemaHashDiffers()
    {
        var files = new FakeSchemaFiles("p1", "s1");
        var validator = new HandshakeValidator(files, "token");
        var readsAfterStart = files.ReadCount;

        Assert.Equal(HandshakeResult.Accepted,
            validator.Validate(new Hello { ProtocolHash = "p1", SchemaHash = "s1", Session = "token" }));
        Assert.Equal(readsAfterStart, files.ReadCount);

        Assert.Equal(HandshakeResult.SchemaMismatch,
            validator.Validate(new Hello { ProtocolHash = "p1", SchemaHash = "s9", Session = "token" }));
        Assert.Equal(readsAfterStart + 1, files.ReadCount);
    }

    [Fact]
    public void WrongSession_IsRejectedAsBadSession()
    {
        var validator = new HandshakeValidator(new FakeSchemaFiles("p1", "s1"), "token");
        var hello = new Hello { ProtocolHash = "p1", SchemaHash = "s1", Session = "other" };
        Assert.Equal(HandshakeResult.BadSession, validator.Validate(hello));
    }

    [Fact]
    public void BuildIsNotCompared()
    {
        var validator = new HandshakeValidator(new FakeSchemaFiles("p1", "s1"), "token");
        var hello = new Hello { ProtocolHash = "p1", SchemaHash = "s1", Session = "token", Build = "anything" };
        Assert.Equal(HandshakeResult.Accepted, validator.Validate(hello));
    }

    [Theory]
    [InlineData(HandshakeResult.ProtocolMismatch, HelloRejectCode.ProtocolMismatch, "Runtime version mismatch. Rebuild Runtime.")]
    [InlineData(HandshakeResult.SchemaMismatch, HelloRejectCode.SchemaMismatch, "Runtime version mismatch. Rebuild Runtime.")]
    [InlineData(HandshakeResult.BadSession, HelloRejectCode.BadSession, "Runtime session mismatch. Restart Runtime from the Editor.")]
    public void Rejection_HasTheCodeAndTheMessageForTheUser(
        HandshakeResult result, HelloRejectCode code, string message)
    {
        Assert.Equal(code, HandshakeValidator.ToRejectCode(result));
        Assert.Equal(message, HandshakeValidator.Describe(result));
    }

    [Fact]
    public void Accepted_HasNoRejection()
    {
        Assert.Throws<ArgumentOutOfRangeException>(() => HandshakeValidator.ToRejectCode(HandshakeResult.Accepted));
    }
}

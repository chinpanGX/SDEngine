using System.Net;
using System.Net.Sockets;
using SDEngine.Editor.Core.Connection;
using SDEngine.Editor.Core.Protocol;
using Xunit;

namespace SDEngine.Editor.Tests.Connection;

public class HandshakeRejectTests
{
    private static readonly TimeSpan s_timeout = TimeSpan.FromSeconds(5);

    private sealed class FixedHashes(string protocolHash, string schemaHash) : IHandshakeHashSource
    {
        public string ProtocolHash { get; } = protocolHash;

        public string ReadSchemaHash() => schemaHash;
    }

    private static RuntimeListener CreateListener() =>
        new(0, new SynchronizationContext(), new HandshakeValidator(new FixedHashes("p1", "s1"), "token"));

    private static async Task<TcpClient> ConnectAsync(RuntimeListener listener)
    {
        var client = new TcpClient { NoDelay = true };
        await client.ConnectAsync(IPAddress.Loopback, listener.Port).WaitAsync(s_timeout);
        return client;
    }

    private static async Task SendHelloAsync(TcpClient client, string protocolHash, string schemaHash, string session)
    {
        var hello = new Hello { ProtocolHash = protocolHash, SchemaHash = schemaHash, Session = session };
        var json = Envelope.Create(EnvelopeKind.Event, Hello.MessageType, hello).ToJson();
        await client.GetStream().WriteAsync(FrameWriter.Encode(json)).AsTask().WaitAsync(s_timeout);
    }

    // 接続が閉じるまでのフレームを全部読む。
    private static async Task<List<Envelope>> ReadUntilClosedAsync(TcpClient client)
    {
        var reader = new FrameReader();
        var buffer = new byte[4096];
        var envelopes = new List<Envelope>();
        using var cancellation = new CancellationTokenSource(s_timeout);
        while (true)
        {
            var count = await client.GetStream().ReadAsync(buffer, cancellation.Token);
            if (count == 0)
            {
                return envelopes;
            }
            envelopes.AddRange(reader.Feed(buffer.AsSpan(0, count)).Select(Envelope.Parse));
        }
    }

    [Fact]
    public async Task ProtocolMismatch_SendsHelloReject_ClosesTheConnection_AndRaisesTheReason()
    {
        using var listener = CreateListener();
        var rejected = new TaskCompletionSource<(HelloRejectCode Code, string Message)>();
        listener.HandshakeRejected += (code, message) => rejected.TrySetResult((code, message));
        listener.Start();

        using var client = await ConnectAsync(listener);
        await SendHelloAsync(client, "other", "s1", "token");

        var received = await ReadUntilClosedAsync(client);
        var reject = Assert.Single(received);
        Assert.Equal(HelloReject.MessageType, reject.Type);
        Assert.Equal(HelloRejectCode.ProtocolMismatch, reject.ReadBody<HelloReject>().Code);

        var (code, message) = await rejected.Task.WaitAsync(s_timeout);
        Assert.Equal(HelloRejectCode.ProtocolMismatch, code);
        Assert.Equal("Runtime version mismatch. Rebuild Runtime.", message);
        Assert.Equal(message, reject.ReadBody<HelloReject>().Message);
    }

    [Theory]
    [InlineData("p1", "other", "token", HelloRejectCode.SchemaMismatch)]
    [InlineData("p1", "s1", "other", HelloRejectCode.BadSession)]
    public async Task OtherMismatches_AreRejectedWithTheirOwnCode(
        string protocolHash, string schemaHash, string session, HelloRejectCode expected)
    {
        using var listener = CreateListener();
        listener.Start();

        using var client = await ConnectAsync(listener);
        await SendHelloAsync(client, protocolHash, schemaHash, session);

        var reject = Assert.Single(await ReadUntilClosedAsync(client));
        Assert.Equal(expected, reject.ReadBody<HelloReject>().Code);
    }

    [Fact]
    public async Task MatchingHello_ReceivesHelloAck_AndStaysConnected()
    {
        using var listener = CreateListener();
        var received = new TaskCompletionSource<Envelope>();
        listener.MessageReceived += envelope => received.TrySetResult(envelope);
        var rejected = false;
        listener.HandshakeRejected += (_, _) => rejected = true;
        listener.Start();

        using var client = await ConnectAsync(listener);
        await SendHelloAsync(client, "p1", "s1", "token");

        Assert.Equal(Hello.MessageType, (await received.Task.WaitAsync(s_timeout)).Type);
        var buffer = new byte[4096];
        var reader = new FrameReader();
        using var cancellation = new CancellationTokenSource(s_timeout);
        IReadOnlyList<string> frames;
        do
        {
            var count = await client.GetStream().ReadAsync(buffer, cancellation.Token);
            Assert.NotEqual(0, count);
            frames = reader.Feed(buffer.AsSpan(0, count));
        }
        while (frames.Count == 0);
        Assert.Equal(HelloAck.MessageType, Envelope.Parse(frames[0]).Type);
        Assert.True(listener.IsConnected);
        Assert.False(rejected);
    }

    [Fact]
    public async Task FirstMessageThatIsNotHello_IsRejectedAsProtocolMismatch()
    {
        using var listener = CreateListener();
        listener.Start();

        using var client = await ConnectAsync(listener);
        var json = Envelope.Create(EnvelopeKind.Event, Bye.MessageType, new Bye()).ToJson();
        await client.GetStream().WriteAsync(FrameWriter.Encode(json)).AsTask().WaitAsync(s_timeout);

        var reject = Assert.Single(await ReadUntilClosedAsync(client));
        Assert.Equal(HelloRejectCode.ProtocolMismatch, reject.ReadBody<HelloReject>().Code);
    }
}

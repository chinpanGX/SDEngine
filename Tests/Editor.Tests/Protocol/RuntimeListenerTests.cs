using System.Net;
using System.Net.Sockets;
using SDEngine.Editor.Core.Protocol;
using Xunit;

namespace SDEngine.Editor.Tests.Protocol;

public class RuntimeListenerTests
{
    private static readonly TimeSpan s_timeout = TimeSpan.FromSeconds(5);

    // UI スレッドの代わり。Post されたものを、1 本の専用スレッドで順に実行する。
    private sealed class FakeUiContext : SynchronizationContext, IDisposable
    {
        private readonly System.Collections.Concurrent.BlockingCollection<(SendOrPostCallback, object?)> _queue = [];
        private readonly Thread _thread;

        public FakeUiContext()
        {
            _thread = new Thread(() =>
            {
                SetSynchronizationContext(this);
                foreach (var (callback, state) in _queue.GetConsumingEnumerable())
                {
                    callback(state);
                }
            })
            { IsBackground = true };
            _thread.Start();
        }

        public int ThreadId => _thread.ManagedThreadId;

        public override void Post(SendOrPostCallback d, object? state) => _queue.Add((d, state));

        public void Dispose()
        {
            _queue.CompleteAdding();
            _thread.Join();
        }
    }

    private static async Task<TcpClient> ConnectAsync(RuntimeListener listener)
    {
        var client = new TcpClient { NoDelay = true };
        await client.ConnectAsync(IPAddress.Loopback, listener.Port).WaitAsync(s_timeout);
        return client;
    }

    private static async Task WriteFrameAsync(TcpClient client, string json)
    {
        await client.GetStream().WriteAsync(FrameWriter.Encode(json)).AsTask().WaitAsync(s_timeout);
    }

    private static async Task<string?> ReadFrameAsync(TcpClient client)
    {
        var reader = new FrameReader();
        var buffer = new byte[4096];
        using var cancellation = new CancellationTokenSource(s_timeout);
        while (true)
        {
            var count = await client.GetStream().ReadAsync(buffer, cancellation.Token);
            if (count == 0)
            {
                return null;
            }
            var frames = reader.Feed(buffer.AsSpan(0, count));
            if (frames.Count > 0)
            {
                return frames[0];
            }
        }
    }

    [Fact]
    public async Task Listener_ReceivesHelloFromLoopbackClient_OnUiContext()
    {
        using var ui = new FakeUiContext();
        using var listener = CreateOn(ui);
        var received = new TaskCompletionSource<(Envelope Envelope, int ThreadId)>();
        listener.MessageReceived += envelope =>
            received.TrySetResult((envelope, Environment.CurrentManagedThreadId));
        listener.Start();

        using var client = await ConnectAsync(listener);
        await WriteFrameAsync(client, """{"kind":"evt","type":"Hello","body":{"pid":42,"session":"abc"}}""");

        var (envelope, threadId) = await received.Task.WaitAsync(s_timeout);
        Assert.Equal("Hello", envelope.Type);
        Assert.Equal(42, envelope.ReadBody<Hello>().Pid);
        Assert.Equal(ui.ThreadId, threadId);
    }

    [Fact]
    public async Task Listener_SendsEnvelopeToTheRuntime()
    {
        using var listener = new RuntimeListener(0, new SynchronizationContext());
        listener.Start();
        using var client = await ConnectAsync(listener);
        await WaitUntilAsync(() => listener.IsConnected);

        var result = listener.Send(Envelope.Create(EnvelopeKind.Event, HelloAck.MessageType, new HelloAck()));
        Assert.Equal(SendResult.Sent, result);

        var frame = await ReadFrameAsync(client);
        Assert.NotNull(frame);
        Assert.Equal("HelloAck", Envelope.Parse(frame).Type);
    }

    [Fact]
    public async Task Listener_SecondConnection_IsClosedWithoutHelloReject()
    {
        using var listener = new RuntimeListener(0, new SynchronizationContext());
        listener.Start();
        using var first = await ConnectAsync(listener);
        await WaitUntilAsync(() => listener.IsConnected);

        using var second = await ConnectAsync(listener);
        Assert.Null(await ReadFrameAsync(second));
        Assert.True(listener.IsConnected);
    }

    [Fact]
    public async Task Listener_AfterTheRuntimeDisconnects_AcceptsANewConnection()
    {
        using var listener = new RuntimeListener(0, new SynchronizationContext());
        var disconnected = new TaskCompletionSource();
        listener.Disconnected += () => disconnected.TrySetResult();
        listener.Start();

        using (var first = await ConnectAsync(listener))
        {
            await WaitUntilAsync(() => listener.IsConnected);
        }
        await disconnected.Task.WaitAsync(s_timeout);

        using var again = await ConnectAsync(listener);
        await WaitUntilAsync(() => listener.IsConnected);
        Assert.Equal(SendResult.Sent, listener.Send(Envelope.Create(EnvelopeKind.Event, Bye.MessageType, new Bye())));
        Assert.Equal("Bye", Envelope.Parse((await ReadFrameAsync(again))!).Type);
    }

    [Fact]
    public async Task Listener_BrokenMessage_ClosesTheConnectionAndReportsTheReason()
    {
        using var listener = new RuntimeListener(0, new SynchronizationContext());
        var reason = new TaskCompletionSource<string>();
        listener.ProtocolError += message => reason.TrySetResult(message);
        listener.Start();

        using var client = await ConnectAsync(listener);
        await WriteFrameAsync(client, "{ this is not json");

        Assert.Contains("InvalidJson", await reason.Task.WaitAsync(s_timeout));
        Assert.Null(await ReadFrameAsync(client));
    }

    [Fact]
    public void Send_WithoutAConnection_ReturnsNotConnected()
    {
        using var listener = new RuntimeListener(0, new SynchronizationContext());
        listener.Start();
        Assert.Equal(SendResult.NotConnected,
            listener.Send(Envelope.Create(EnvelopeKind.Event, Bye.MessageType, new Bye())));
    }

    [Fact]
    public void StartThenImmediateDispose_Repeatedly_DoesNotThrowOrRaiseErrors()
    {
        // 開始してすぐ止めると、停止が Accept より先に済んで Not listening になる競合があった。
        var unhandled = new List<Exception>();
        UnhandledExceptionEventHandler handler = (_, e) => unhandled.Add((Exception)e.ExceptionObject);
        AppDomain.CurrentDomain.UnhandledException += handler;
        try
        {
            var errors = 0;
            for (var i = 0; i < 3000; i++)
            {
                var listener = new RuntimeListener(0, null);
                listener.ProtocolError += _ => Interlocked.Increment(ref errors);
                listener.Start();
                if (i % 3 == 1)
                {
                    Thread.Yield();
                }
                listener.Dispose();
            }
            Assert.Equal(0, errors);
            Assert.Empty(unhandled);
        }
        finally
        {
            AppDomain.CurrentDomain.UnhandledException -= handler;
        }
    }

    private static RuntimeListener CreateOn(FakeUiContext ui) => new(0, ui);

    private static async Task WaitUntilAsync(Func<bool> condition)
    {
        var deadline = DateTime.UtcNow + s_timeout;
        while (!condition())
        {
            Assert.True(DateTime.UtcNow < deadline, "条件が成り立たなかった");
            await Task.Delay(5);
        }
    }
}

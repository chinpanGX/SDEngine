using System.Net;
using System.Net.Sockets;
using SDEngine.Editor.Core.Protocol;
using Xunit;

namespace SDEngine.Editor.Tests.Protocol;

public class RuntimeListenerChannelTests
{
    private static readonly TimeSpan s_timeout = TimeSpan.FromSeconds(5);

    [Fact]
    public async Task Channel_PassesConnectionEventsAndSendsThroughTheListener()
    {
        // context を渡さず、通信のスレッドでそのままイベントを呼ばせる（UI スレッドを持たないテストのため）。
        using var listener = new RuntimeListener(0, new SynchronizationContext());
        using var channel = new RuntimeListenerChannel(listener);
        var connected = new TaskCompletionSource();
        var disconnected = new TaskCompletionSource();
        channel.Connected += () => connected.TrySetResult();
        channel.Disconnected += () => disconnected.TrySetResult();
        listener.Start();

        Assert.False(channel.IsConnected);
        using var client = new TcpClient { NoDelay = true };
        await client.ConnectAsync(IPAddress.Loopback, listener.Port).WaitAsync(s_timeout);
        await connected.Task.WaitAsync(s_timeout);
        Assert.True(channel.IsConnected);

        var envelope = Envelope.Create(EnvelopeKind.Command, SetTool.MessageType, new SetTool { Tool = GizmoTool.Rotate });
        Assert.Equal(SendResult.Sent, channel.Send(envelope));

        var reader = new FrameReader();
        var buffer = new byte[4096];
        using var cancellation = new CancellationTokenSource(s_timeout);
        string? frame = null;
        while (frame is null)
        {
            var count = await client.GetStream().ReadAsync(buffer, cancellation.Token);
            Assert.True(count > 0);
            var frames = reader.Feed(buffer.AsSpan(0, count));
            frame = frames.Count > 0 ? frames[0] : null;
        }
        Assert.Equal(GizmoTool.Rotate, Envelope.Parse(frame).ReadBody<SetTool>().Tool);

        client.Close();
        await disconnected.Task.WaitAsync(s_timeout);
        Assert.Equal(SendResult.NotConnected, channel.Send(envelope));
    }
}

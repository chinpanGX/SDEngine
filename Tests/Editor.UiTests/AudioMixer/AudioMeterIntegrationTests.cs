using SDEngine.Editor.Core.Connection;
using SDEngine.Editor.Core.Protocol;
using SDEngine.Editor.UiTests.SceneView;
using Xunit;

namespace SDEngine.Editor.UiTests;

// 鳴っている大きさの購読が、--null-render のランタイムでも答える（L2-i）。画面は使わない。
public sealed class AudioMeterIntegrationTests
{
    // どこでも使っていない GUID。
    private const string UnusedMixer = "0123456789abcdef0123456789abcdef";

    private static readonly TimeSpan s_connectWait = TimeSpan.FromSeconds(30);
    private static readonly TimeSpan s_answerWait = TimeSpan.FromSeconds(5);

    [Fact]
    public async Task NullRender_AnswersTheSubscription()
    {
        using var manager = RuntimeConnectionManager.CreateForRealRuntime(RuntimeExe.Path, ["--null-render", "--test-mode"]);
        using var client = new RuntimeQueryClient(manager.Channel);
        manager.Start();
        await manager.WaitForStateAsync(ConnectionState.Connected, s_connectWait);

        client.Send(EnvelopeKind.Command, SubscribeAudioMeters.MessageType, new SubscribeAudioMeters { Guid = UnusedMixer });

        var deadline = DateTime.UtcNow + s_answerWait;
        while (client.Events<AudioMeters>(AudioMeters.MessageType).Count == 0)
        {
            Assert.True(DateTime.UtcNow < deadline, "AudioMeters が 5 秒以内に届かなかった");
            await Task.Delay(20);
        }
        var meters = client.Events<AudioMeters>(AudioMeters.MessageType)[0];
        Assert.Equal(UnusedMixer, meters.Guid);
        Assert.Empty(meters.FileIds);
        Assert.Empty(meters.Peaks);
    }
}

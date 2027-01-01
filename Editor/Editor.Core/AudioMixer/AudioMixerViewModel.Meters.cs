using SDEngine.Editor.Core.Assets;
using SDEngine.Editor.Core.Protocol;

namespace SDEngine.Editor.Core.AudioMixer;

// 鳴っている大きさの購読と表示。
public sealed partial class AudioMixerViewModel
{
    /// <summary>最大値（1 が 0 dB）を、表示の dB にする。0 は、いちばん下。</summary>
    public static double ToDecibels(float peak)
    {
        return peak > 0
            ? Math.Clamp(20 * Math.Log10(peak), AudioMixerSerializer.MinVolume, AudioMixerSerializer.MaxVolume)
            : AudioMixerSerializer.MinVolume;
    }

    // 購読は全置き換え。同じ中身は送り直さない。つなぎ直したあとは、ランタイムが忘れているので、もう一度送る。
    private void Subscribe(bool resend)
    {
        var wanted = _isVisible && _guid is { } guid ? guid.ToString() : string.Empty;
        if (_channel is null || (wanted == _subscribed && !(resend && wanted.Length > 0)))
        {
            return;
        }
        _subscribed = wanted;
        _channel.Send(Envelope.Create(EnvelopeKind.Command, SubscribeAudioMeters.MessageType, new SubscribeAudioMeters { Guid = wanted }));
    }

    private void OnConnected()
    {
        Subscribe(true);
    }

    private void ResetMeters()
    {
        foreach (var group in Groups)
        {
            group.Meter = AudioMixerSerializer.MinVolume;
        }
    }

    private void OnMessageReceived(Envelope envelope)
    {
        if (envelope.Type != AudioMeters.MessageType || _subscribed.Length == 0)
        {
            return;
        }
        var meters = envelope.ReadBody<AudioMeters>();
        // 替える前の Audio Mixer の値が、遅れて届くことがある。
        if (meters.Guid != _subscribed)
        {
            return;
        }
        // 届いた値だけを出す。空の並び（その Audio Mixer を使っていない）では、全部がいちばん下になる。
        var peaks = new Dictionary<long, float>();
        for (var index = 0; index < Math.Min(meters.FileIds.Count, meters.Peaks.Count); index++)
        {
            peaks[meters.FileIds[index]] = meters.Peaks[index];
        }
        foreach (var group in Groups)
        {
            group.Meter = ToDecibels(peaks.GetValueOrDefault(group.FileId));
        }
    }
}

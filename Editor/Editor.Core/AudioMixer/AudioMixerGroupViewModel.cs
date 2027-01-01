using System.Collections.ObjectModel;
using CommunityToolkit.Mvvm.ComponentModel;
using SDEngine.Editor.Core.Assets;

namespace SDEngine.Editor.Core.AudioMixer;

/// <summary>Audio Mixer のパネルの、グループ 1 つの列。値を変える操作は、パネルの ViewModel へ渡す。</summary>
public sealed partial class AudioMixerGroupViewModel : ObservableObject
{
    private readonly AudioMixerViewModel _owner;

    /// <summary>つまみと欄の値（dB）。入れただけでは、アセットは変わらない。<see cref="CommitVolume"/> で 1 回だけ書く。</summary>
    [ObservableProperty]
    private double _volume;

    /// <summary>鳴っている大きさ（dB）。-80〜20。</summary>
    [ObservableProperty]
    private double _meter = AudioMixerSerializer.MinVolume;

    [ObservableProperty]
    private string _name = string.Empty;

    [ObservableProperty]
    private int _depth;

    [ObservableProperty]
    private bool _canExposeVolume;

    private bool _isMuted;
    private bool _isSolo;
    private bool _isBypassed;
    private float _assetVolume;

    internal AudioMixerGroupViewModel(AudioMixerViewModel owner, long fileId, bool isMaster)
    {
        _owner = owner;
        FileId = fileId;
        IsMaster = isMaster;
    }

    public long FileId { get; }

    /// <summary>Master は消せず、親も変えられない。</summary>
    public bool IsMaster { get; }

    public bool CanRemove => !IsMaster;

    /// <summary>掛ける順。</summary>
    public ObservableCollection<AudioMixerEffectViewModel> Effects { get; } = [];

    /// <summary>並びの終わりに、加工を足す。</summary>
    public void AddEffect(string typeName) => _owner.AddEffect(FileId, typeName);

    public bool IsMuted
    {
        get => _isMuted;
        set => _owner.SetMute(FileId, value);
    }

    public bool IsSolo
    {
        get => _isSolo;
        set => _owner.SetSolo(FileId, value);
    }

    public bool IsBypassed
    {
        get => _isBypassed;
        set => _owner.SetBypass(FileId, value);
    }

    /// <summary>つまみを離したときと、欄を確定したときに呼ぶ。途中の値を Undo の履歴に積まないため。</summary>
    public void CommitVolume()
    {
        // 書かなかったとき（範囲の外を収めると今と同じ、数でない）は、入れた値が表示に残る。アセットの値へ戻す。
        if (!_owner.SetVolume(FileId, (float)Volume))
        {
            Volume = _assetVolume;
        }
    }

    internal void Update(AudioMixerGroupData group, int depth, float volume, bool canExpose)
    {
        Name = group.Name;
        Depth = depth;
        _assetVolume = volume;
        Volume = volume;
        CanExposeVolume = canExpose;
        SetProperty(ref _isMuted, group.IsMuted, nameof(IsMuted));
        SetProperty(ref _isSolo, group.IsSolo, nameof(IsSolo));
        SetProperty(ref _isBypassed, group.IsBypassed, nameof(IsBypassed));
    }

    internal void UpdateEffects(AudioMixerGroupData group, IReadOnlyDictionary<string, float> values, IReadOnlySet<string> exposed)
    {
        // 並びと種類が同じなら、作り直さない（編集中の欄が入れ替わらないようにする）。
        if (!Effects.Select(effect => (effect.FileId, effect.Name)).SequenceEqual(group.Effects.Select(effect => (effect.FileId, effect.TypeName))))
        {
            var old = Effects.ToDictionary(effect => effect.FileId);
            Effects.Clear();
            foreach (var effect in group.Effects)
            {
                Effects.Add(old.GetValueOrDefault(effect.FileId) is { } kept && kept.Name == effect.TypeName
                    ? kept
                    : new AudioMixerEffectViewModel(_owner, effect.FileId, effect.TypeName));
            }
        }
        for (var index = 0; index < group.Effects.Count; index++)
        {
            Effects[index].Update(group.Effects[index], index, group.Effects.Count, values, exposed);
        }
    }
}

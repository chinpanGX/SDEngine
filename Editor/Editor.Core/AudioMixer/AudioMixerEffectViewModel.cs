using CommunityToolkit.Mvvm.ComponentModel;
using SDEngine.Editor.Core.Assets;

namespace SDEngine.Editor.Core.AudioMixer;

/// <summary>グループの列に並ぶ加工 1 つ。操作は、パネルの ViewModel へ渡す。</summary>
public sealed partial class AudioMixerEffectViewModel : ObservableObject
{
    private readonly AudioMixerViewModel _owner;
    private bool _isBypassed;
    private int _index;

    /// <summary>並びの初めでは偽。</summary>
    [ObservableProperty]
    private bool _canMoveUp;

    /// <summary>並びの終わりでは偽。</summary>
    [ObservableProperty]
    private bool _canMoveDown;

    internal AudioMixerEffectViewModel(AudioMixerViewModel owner, long fileId, string name)
    {
        _owner = owner;
        FileId = fileId;
        Name = name;
        Parameters = (AudioMixerEffectTypes.Find(name)?.Parameters ?? [])
            .Where(info => info.IsShown)
            .Select(info => new AudioMixerParameterViewModel(owner, fileId, info))
            .ToList();
    }

    public long FileId { get; }

    /// <summary><c>m_EffectName</c>。</summary>
    public string Name { get; }

    /// <summary>Attenuation と知らない加工では、空。画面に出さない項目は入れない。</summary>
    public IReadOnlyList<AudioMixerParameterViewModel> Parameters { get; }

    /// <summary>知っている加工だけ真。偽なら、Bypass のボタンを出さない。</summary>
    public bool CanBypass => AudioMixerEffectTypes.Find(Name) is not null;

    /// <summary>Attenuation だけ偽。</summary>
    public bool CanRemove => Name != AudioMixerEffectTypes.Attenuation;

    public bool IsBypassed
    {
        get => _isBypassed;
        set => _owner.SetEffectBypass(FileId, value);
    }

    public void MoveUp() => _owner.MoveEffect(FileId, _index - 1);

    public void MoveDown() => _owner.MoveEffect(FileId, _index + 1);

    public void Remove() => _owner.RemoveEffect(FileId);

    /// <param name="values">選んでいる Snapshot の、加工の値。</param>
    /// <param name="exposed">名前の付いた項目の鍵。</param>
    internal void Update(
        AudioMixerEffectData effect, int index, int count, IReadOnlyDictionary<string, float> values, IReadOnlySet<string> exposed)
    {
        _index = index;
        CanMoveUp = index > 0;
        CanMoveDown = index < count - 1;
        SetProperty(ref _isBypassed, effect.IsBypassed, nameof(IsBypassed));
        foreach (var parameter in Parameters)
        {
            var guid = effect.ParameterGuids.GetValueOrDefault(parameter.Name);
            parameter.Update(
                guid is null ? parameter.Default : values.GetValueOrDefault(guid, parameter.Default),
                guid is not null, guid is not null && !exposed.Contains(guid));
        }
    }
}

/// <summary>加工の項目 1 つの欄。</summary>
public sealed partial class AudioMixerParameterViewModel : ObservableObject
{
    // これより大きい値は decimal に入らない。範囲の外の値を持つファイルでだけ起きる。
    private const float MaxRounded = 1e20f;

    private readonly AudioMixerViewModel _owner;
    private readonly float _scale;
    private double _shown;

    /// <summary>画面の値（ファイルの値 × Scale）。入れただけでは、アセットは変わらない。<see cref="Commit"/> で 1 回だけ書く。</summary>
    [ObservableProperty]
    private double _value;

    /// <summary>ファイルに項目の鍵があるとき真。</summary>
    [ObservableProperty]
    private bool _canEdit;

    /// <summary>鍵があり、まだ名前が無いとき真。</summary>
    [ObservableProperty]
    private bool _canExpose;

    internal AudioMixerParameterViewModel(AudioMixerViewModel owner, long effectId, AudioMixerParameterInfo info)
    {
        _owner = owner;
        _scale = info.Scale;
        EffectId = effectId;
        Name = info.Name;
        Unit = info.Unit;
        Default = info.Default;
    }

    /// <summary>加工の fileID。AutomationId に使う。</summary>
    public long EffectId { get; }

    public string Name { get; }

    public string Unit { get; }

    internal float Default { get; }

    /// <summary>欄を確定したときに呼ぶ。Value が表示した値のままなら、書かない。書けなければ、アセットの値へ戻す。</summary>
    public void Commit()
    {
        if (Value != _shown && !_owner.SetEffectValue(EffectId, Name, (float)(Value / _scale)))
        {
            Value = _shown;
        }
    }

    public void Expose() => _owner.ExposeEffectParameter(EffectId, Name);

    internal void Update(float value, bool canEdit, bool canExpose)
    {
        var scaled = value * _scale;
        // float をそのまま double にすると、0.3 が 0.30000001192… と出る。float の桁数に丸める。
        _shown = MathF.Abs(scaled) < MaxRounded ? (double)(decimal)scaled : scaled;
        Value = _shown;
        CanEdit = canEdit;
        CanExpose = canExpose;
    }
}

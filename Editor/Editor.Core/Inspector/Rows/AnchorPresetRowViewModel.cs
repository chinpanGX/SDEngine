namespace SDEngine.Editor.Core.Inspector.Rows;

/// <summary>
/// Rect Transform のアンカーのプリセットの行。ボタンに今のプリセットの図と横と縦の名前を出し、押すと 16 個から選べる。
/// 値の読み書きは <see cref="RectTransformEditorViewModel"/> が行う。
/// </summary>
public sealed class AnchorPresetRowViewModel : InspectorRowViewModel
{
    private readonly Func<string> _presetName;
    private readonly Action<AnchorPreset, bool> _select;
    private bool _isEnabled = true;

    internal AnchorPresetRowViewModel(Func<string> presetName, Action<AnchorPreset, bool> select)
    {
        _presetName = presetName;
        _select = select;
    }

    public override string Label => "Anchor Preset";

    public override bool IsVisible => true;

    /// <summary>UI 自動化の ID。16 個のボタンは、これに <c>.&lt;Key&gt;</c> を足す。</summary>
    public string AutomationId => $"Inspector.{RectTransformEditorViewModel.TypeName}.Preset";

    /// <summary>今のアンカーと同じプリセットの名前。どれとも違えば <c>Custom</c>。</summary>
    public string PresetName => _presetName();

    /// <summary>今のアンカーと同じプリセット。どれとも違えば null。</summary>
    public AnchorPreset? Current => Presets.FirstOrDefault(preset => preset.Name == PresetName);

    /// <summary>ボタンに出す、横と縦の名前。どれとも違えば <c>custom</c>。</summary>
    public string Summary => Current is { } preset ? $"{preset.Horizontal} / {preset.Vertical}" : "custom";

    public IReadOnlyList<AnchorPreset> Presets => AnchorPresets.All;

    /// <summary>偽のとき、プリセットは選べない。</summary>
    public bool IsEnabled
    {
        get => _isEnabled;
        internal set => SetProperty(ref _isEnabled, value);
    }

    /// <summary>
    /// プリセットを選ぶ。<paramref name="alignToParent"/> が偽なら見た目の四角を保ち、真なら位置と大きさも親に合わせる。
    /// </summary>
    public void Select(AnchorPreset preset, bool alignToParent)
    {
        _select(preset, alignToParent);
    }

    internal void NotifyChanged()
    {
        OnPropertyChanged(nameof(PresetName));
        OnPropertyChanged(nameof(Current));
        OnPropertyChanged(nameof(Summary));
    }
}

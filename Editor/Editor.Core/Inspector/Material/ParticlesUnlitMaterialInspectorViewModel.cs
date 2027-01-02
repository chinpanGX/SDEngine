using SDEngine.Editor.Core.Assets;
using SDEngine.Editor.Core.Commands;
using SDEngine.Editor.Core.Inspector.Fields;
using SDEngine.Editor.Core.Undo;

namespace SDEngine.Editor.Core.Inspector.Material;

/// <summary>
/// HDR の色だけの行（画像を持たない Emission）。R、G、B を数値の欄で出す。値は 0 以上で、上限は無い。
/// 1 つの欄の確定が Undo 1 回。A は変えない。
/// </summary>
public sealed class MaterialHdrColorRowViewModel : MaterialRowViewModel
{
    private static readonly string[] ChannelNames = ["R", "G", "B"];

    private readonly MaterialInspectorViewModelBase _owner;
    private readonly string _property;

    internal MaterialHdrColorRowViewModel(MaterialInspectorViewModelBase owner, string label, string id, string property)
        : base(label, id)
    {
        _owner = owner;
        _property = property;
        Components =
        [
            .. Enumerable.Range(0, ChannelNames.Length).Select(index => new VectorComponentViewModel(
                ChannelNames[index], () => Channel(index), value => SetChannel(index, value), $"{AutomationId}.{ChannelNames[index]}")),
        ];
    }

    public IReadOnlyList<VectorComponentViewModel> Components { get; }

    /// <summary>見本の色の <c>#RRGGBB</c>（0〜1 に収めた表示用）。</summary>
    public string Hex
    {
        get
        {
            var color = _owner.Document.GetColor(_property);
            return $"#{Byte(color.R):X2}{Byte(color.G):X2}{Byte(color.B):X2}";
            static int Byte(float channel) => (int)MathF.Round(Math.Clamp(channel, 0f, 1f) * 255f);
        }
    }

    internal override void Refresh()
    {
        base.Refresh();
        foreach (var component in Components)
        {
            component.NotifyChanged();
        }
    }

    private float Channel(int index)
    {
        var color = _owner.Document.GetColor(_property);
        return index switch { 0 => color.R, 1 => color.G, _ => color.B };
    }

    private void SetChannel(int index, float value)
    {
        // 有限でない値は捨てる（.mat に NaN を書かない）。
        if (!float.IsFinite(value))
        {
            return;
        }
        var channel = Math.Max(0f, value);
        if (channel == Channel(index))
        {
            return;
        }
        var color = _owner.Document.GetColor(_property);
        _owner.Apply(new ColorChange(_property, index switch
        {
            0 => color with { R = channel },
            1 => color with { G = channel },
            _ => color with { B = channel },
        }));
    }
}

/// <summary>数だけの行（Near Fade、Far Fade）。値は 0 以上で、上限は無い。1 回の確定が Undo 1 回。</summary>
public sealed class MaterialFloatRowViewModel : MaterialRowViewModel
{
    private readonly MaterialInspectorViewModelBase _owner;
    private readonly string _property;
    private readonly Func<bool>? _visible;

    internal MaterialFloatRowViewModel(
        MaterialInspectorViewModelBase owner, string label, string id, string property, Func<bool>? visible = null)
        : base(label, id)
    {
        _owner = owner;
        _property = property;
        _visible = visible;
    }

    public override bool IsVisible => _visible?.Invoke() ?? true;

    public float Value
    {
        get => _owner.Document.GetFloat(_property);
        set
        {
            // 有限でない値は捨てる（.mat に NaN を書かない）。
            if (!float.IsFinite(value))
            {
                return;
            }
            var clamped = Math.Max(0f, value);
            if (clamped != Value)
            {
                _owner.Apply(new FloatChange(_property, clamped));
            }
        }
    }
}

/// <summary>
/// 粒用の光を受けない材質（Particles/Unlit）の Inspector。Shader、Surface Options（Blending Mode）、Surface Inputs（Base Map、Emission）、
/// Advanced Options（Soft Particles）の順。
/// </summary>
public sealed class ParticlesUnlitMaterialInspectorViewModel : MaterialInspectorViewModelBase
{
    public ParticlesUnlitMaterialInspectorViewModel(MaterialDocument document, UndoStack undo, AssetReferenceCatalog? assets = null)
        : base(document, undo, assets)
    {
        var softParticles = new MaterialToggleRowViewModel(
            this, "Soft Particles", "SoftParticles", ParticlesUnlitProperties.SoftParticlesEnabled);
        Sections =
        [
            new MaterialSectionViewModel("Surface Options", "SurfaceOptions",
            [
                new MaterialChoiceRowViewModel(
                    this, "Blending Mode", "BlendingMode", ParticlesUnlitProperties.Blend, ParticlesUnlitProperties.BlendModes),
            ]),
            new MaterialSectionViewModel("Surface Inputs", "SurfaceInputs",
            [
                new MaterialTextureRowViewModel(
                    this, "Base Map", "BaseMap", ParticlesUnlitProperties.BaseMap, colorProperty: ParticlesUnlitProperties.BaseColor),
                new MaterialHdrColorRowViewModel(this, "Emission", "Emission", ParticlesUnlitProperties.EmissionColor),
            ]),
            new MaterialSectionViewModel("Advanced Options", "AdvancedOptions",
            [
                softParticles,
                new MaterialFloatRowViewModel(
                    this, "Near Fade", "SoftNearFade", ParticlesUnlitProperties.SoftNearFade, () => softParticles.IsChecked),
                new MaterialFloatRowViewModel(
                    this, "Far Fade", "SoftFarFade", ParticlesUnlitProperties.SoftFarFade, () => softParticles.IsChecked),
            ]),
        ];
    }
}

using SDEngine.Editor.Core.Assets;
using SDEngine.Editor.Core.Undo;

namespace SDEngine.Editor.Core.Inspector.Material;

/// <summary>
/// 粒用の光を受ける材質（Particles/Lit）の Inspector。Shader、Surface Options（Blending Mode）、
/// Surface Inputs（Base Map、Metallic、Smoothness、Normal Map、Emission）、Advanced Options（Soft Particles）の順。
/// </summary>
public sealed class ParticlesLitMaterialInspectorViewModel : MaterialInspectorViewModelBase
{
    public ParticlesLitMaterialInspectorViewModel(MaterialDocument document, UndoStack undo, AssetReferenceCatalog? assets = null)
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
                    this, "Base Map", "BaseMap", LitMaterialProperties.BaseMap, colorProperty: LitMaterialProperties.BaseColor),
                new MaterialSliderRowViewModel(this, "Metallic", "Metallic", LitMaterialProperties.Metallic, 0f, 1f),
                new MaterialSliderRowViewModel(this, "Smoothness", "Smoothness", LitMaterialProperties.Smoothness, 0f, 1f),
                new MaterialTextureRowViewModel(
                    this, "Normal Map", "NormalMap", LitMaterialProperties.BumpMap, LitMaterialProperties.BumpScale, 0f, 8f),
                new MaterialHdrColorRowViewModel(this, "Emission", "Emission", LitMaterialProperties.EmissionColor),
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

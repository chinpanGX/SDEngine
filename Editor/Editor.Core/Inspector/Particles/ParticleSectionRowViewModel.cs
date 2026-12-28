using SDEngine.Editor.Core.Inspector.Fields;
using SDEngine.Editor.Core.Inspector.Rows;

namespace SDEngine.Editor.Core.Inspector.Particles;

/// <summary>Particle System の部分（Emission、Shape など）1 つ。見出しと、その下の行。</summary>
public sealed class ParticleSectionRowViewModel : InspectorRowViewModel
{
    private bool _isExpanded = true;

    internal ParticleSectionRowViewModel(string label, BoolFieldViewModel? toggle, IReadOnlyList<FieldRowViewModel> rows)
    {
        Label = label;
        Toggle = toggle;
        Rows = rows;
        AutomationId = $"Inspector.{ParticleSystemEditor.TypeName}.Section.{label.Replace(" ", string.Empty)}";
    }

    public override string Label { get; }

    public override bool IsVisible => true;

    public string AutomationId { get; }

    /// <summary>オンとオフの項目。基本の部分には無い。オフでも、下の欄は編集できる。</summary>
    public BoolFieldViewModel? Toggle { get; }

    public bool HasToggle => Toggle is not null;

    /// <summary>折りたたみの状態。シーンには書かず、選択を替えると開いた状態に戻る。</summary>
    public bool IsExpanded
    {
        get => _isExpanded;
        set => SetProperty(ref _isExpanded, value);
    }

    public IReadOnlyList<FieldRowViewModel> Rows { get; }
}

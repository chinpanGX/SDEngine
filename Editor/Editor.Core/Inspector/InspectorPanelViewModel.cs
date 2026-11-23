using SDEngine.Editor.Core.Layout;
using SDEngine.Editor.Core.Registration;

namespace SDEngine.Editor.Core.Inspector;

/// <summary>
/// Inspector パネルの登録（FR-EDT-11）と、画面の DataContext。中身は <see cref="InspectorViewModel"/>。
/// パネルは、引数の無いコンストラクタで作れる（レイアウトの復元が、シーンの前にも作るため）ので、
/// シーンにつないだ <see cref="InspectorViewModel"/> は、窓が <see cref="PanelCatalog"/> の ViewModelProvider で渡す。
/// </summary>
[EditorPanel(PanelIds.Inspector, "Inspector")]
public sealed class InspectorPanelViewModel
{
    public InspectorPanelViewModel()
    {
    }

    public InspectorPanelViewModel(InspectorViewModel inspector)
    {
        Inspector = inspector;
    }

    /// <summary>つないでいなければ null（画面は何も出さない）。</summary>
    public InspectorViewModel? Inspector { get; }
}
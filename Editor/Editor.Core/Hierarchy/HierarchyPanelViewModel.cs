using CommunityToolkit.Mvvm.ComponentModel;
using SDEngine.Editor.Core.Layout;
using SDEngine.Editor.Core.Registration;

namespace SDEngine.Editor.Core.Hierarchy;

/// <summary>
/// Hierarchy パネルの登録と、画面の DataContext。中身は <see cref="HierarchyViewModel"/>。
/// パネルは、引数の無いコンストラクタで作れる（レイアウトの復元が、シーンの前にも作るため）ので、
/// シーンと選択につないだ <see cref="HierarchyViewModel"/> は、窓が PanelCatalog の ViewModelProvider で渡す。
/// </summary>
[EditorPanel(PanelIds.Hierarchy, "Hierarchy")]
public sealed class HierarchyPanelViewModel : ObservableObject
{
    public HierarchyPanelViewModel()
    {
    }

    public HierarchyPanelViewModel(HierarchyViewModel hierarchy, CreateMenuViewModel? createMenu = null)
    {
        Hierarchy = hierarchy;
        CreateMenu = createMenu;
    }

    /// <summary>再生中は実行中の木に、止めたら編集中のシーンに、<see cref="Hierarchy"/> を替える。</summary>
    public HierarchyPanelViewModel(PlayHierarchyView view, CreateMenuViewModel? createMenu = null)
    {
        ArgumentNullException.ThrowIfNull(view);
        Hierarchy = view.Current;
        CreateMenu = createMenu;
        view.PropertyChanged += (_, e) =>
        {
            if (e.PropertyName == nameof(PlayHierarchyView.Current))
            {
                Hierarchy = view.Current;
                OnPropertyChanged(nameof(Hierarchy));
            }
        };
    }

    /// <summary>作成メニュー。つないでいなければ null（画面は作成の項目を出さない）。</summary>
    public CreateMenuViewModel? CreateMenu { get; }

    /// <summary>つないでいなければ null（画面は何も出さない）。</summary>
    public HierarchyViewModel? Hierarchy { get; private set; }
}

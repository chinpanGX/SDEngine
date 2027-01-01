using CommunityToolkit.Mvvm.ComponentModel;
using SDEngine.Editor.Core.Data;

namespace SDEngine.Editor.Core.Hierarchy;

/// <summary>行のエンティティと Prefab の関係。画面は、これで名前の色、Prefab のアイコン、根の矢印を決める。</summary>
public enum PrefabState
{
    /// <summary>普通のエンティティ。</summary>
    None,

    /// <summary>インスタンスの根（青い名前、Prefab のアイコン、右端の矢印）。</summary>
    Root,

    /// <summary>インスタンスの中のエンティティ（青い名前）。</summary>
    Inside,

    /// <summary>元の Prefab がプロジェクトに無いインスタンス（赤い名前）。根も中も、これになる。</summary>
    Missing,
}

/// <summary>
/// Hierarchy の 1 行。エンティティ 1 つにつき 1 つで、ツリーが変わっても同じ行のオブジェクトを使い続ける
/// （画面の行の入れ物の使い回しと、選択の見た目を保つため）。先頭の「シーンの行」だけは <see cref="IsSceneRow"/> が真。
/// <see cref="IsExpanded"/> 以外は <see cref="HierarchyViewModel"/> が決める（画面からは書かない）。
/// </summary>
public sealed partial class HierarchyRowViewModel : ObservableObject
{
    [ObservableProperty]
    private string _name;

    [ObservableProperty]
    private int _depth;

    [ObservableProperty]
    private bool _hasChildren;

    [ObservableProperty]
    private bool _showExpander;

    [ObservableProperty]
    private bool _isExpanded;

    [ObservableProperty]
    private bool _isSelected;

    [ObservableProperty]
    private bool _isEditing;

    /// <summary>この行のエンティティと祖先がすべて有効か。偽なら画面は文字を灰色にする（Unity と同じく、祖先のどれかが無効なら、自分が有効でも偽）。
    /// 表示だけで、選択や編集はできる。</summary>
    [ObservableProperty]
    private bool _isActive = true;

    /// <summary>Prefab のインスタンスとしての見え方。<see cref="HierarchyViewModel"/> が決める。</summary>
    [ObservableProperty]
    private PrefabState _prefabState;

    /// <summary>Prefab のインスタンスの下に足した子か（元の Prefab には無い）。名前の前に印を出す。<see cref="HierarchyViewModel"/> が決める。</summary>
    [ObservableProperty]
    private bool _isAddedToPrefab;

    /// <summary>シーンの行のうち、今のシーンか（画面は太字にする）。編集中のシーンの行は、いつも真。エンティティの行は偽。</summary>
    [ObservableProperty]
    private bool _isActiveScene;

    [ObservableProperty]
    private string _editingName = "";

    /// <summary>種類のアイコンの鍵。エンティティの主なコンポーネントの型の名前（Camera、Light など）か、<see cref="EntityIconKey"/>。
    /// シーンの行は <see cref="SceneIconKey"/>。画面（HierarchyPanel.xaml）が字形に引く。</summary>
    [ObservableProperty]
    private string _iconKey = EntityIconKey;

    /// <summary>シーンの行のアイコンの鍵。</summary>
    public const string SceneIconKey = "Scene";

    /// <summary>アイコンを決めるコンポーネントを持たないエンティティのアイコンの鍵。</summary>
    public const string EntityIconKey = "Entity";

    internal HierarchyRowViewModel(EntityId id, string name, bool isSceneRow = false)
    {
        Id = id;
        IsSceneRow = isSceneRow;
        _name = name;
    }

    /// <summary>エンティティの ID。シーンの行は default。</summary>
    public EntityId Id { get; }

    public bool IsSceneRow { get; }

    /// <summary>名前の入力を始める（Enter かフォーカスが外れたら <see cref="CommitRename"/>、Esc は <see cref="CancelRename"/>）。シーンの行は入力できない。
    /// すでに別の行が入力中なら、その行を先に確定する。<see cref="EditingName"/> は、いまの名前から始まる。</summary>
    public void BeginRename()
    {
        if (IsSceneRow || IsEditing)
        {
            return;
        }
        EditingStarting?.Invoke(this);
        EditingName = Name;
        IsEditing = true;
    }

    /// <summary>入力を確定する。名前が変わっていれば 1 回の Undo にする。変わっていなければ何も積まない。空の名前もそのまま受ける。</summary>
    public void CommitRename()
    {
        if (!IsEditing)
        {
            return;
        }
        IsEditing = false;
        var text = EditingName;
        if (text != Name)
        {
            RenameRequested?.Invoke(this, text);
        }
        EditingName = Name;
    }

    /// <summary>入力を取りやめて、元の名前に戻す。Undo には積まない。</summary>
    public void CancelRename()
    {
        if (!IsEditing)
        {
            return;
        }
        IsEditing = false;
        EditingName = Name;
    }

    /// <summary>入力を始めるところ（別の行の入力を確定するため）。</summary>
    internal event Action<HierarchyRowViewModel>? EditingStarting;

    /// <summary>確定した新しい名前。<see cref="HierarchyViewModel"/> が Undo に積む。</summary>
    internal event Action<HierarchyRowViewModel, string>? RenameRequested;

    /// <summary>開閉が変わった。画面の開閉ボタンと <see cref="HierarchyViewModel"/> の両方から変わる。</summary>
    internal event Action<HierarchyRowViewModel>? ExpandedChanged;

    partial void OnIsExpandedChanged(bool value)
    {
        ExpandedChanged?.Invoke(this);
    }
}

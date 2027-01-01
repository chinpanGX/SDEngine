using System.Collections.ObjectModel;
using System.Text.Json.Nodes;
using CommunityToolkit.Mvvm.ComponentModel;
using CommunityToolkit.Mvvm.Input;
using SDEngine.Editor.Core.Data;
using SDEngine.Editor.Core.Prefab;
using SDEngine.Editor.Core.Protocol;
using SDEngine.Editor.Core.Selection;
using SDEngine.Editor.Core.Undo;

namespace SDEngine.Editor.Core.Hierarchy;

/// <summary>
/// Hierarchy パネルの ViewModel。<see cref="SceneDocument"/> の木を、見えている行だけの平らな並び
/// （<see cref="VisibleRows"/>）にして出す。先頭はシーンの行。WPF の <c>TreeView</c> でなく平らな一覧にするのは、
/// 仮想化を確実に効かせるため（数百行）。
/// <see cref="SceneDocument.Changed"/> を受けて、変わった所だけを直す（行のオブジェクトは使い回し、一覧の増減と移動だけを通知する）。
/// 選択は <see cref="SelectionService"/> が持ち、ここは <see cref="Click"/> などで書き換えて、<see cref="SelectionService.Changed"/> で行の見た目を直す。
/// UI スレッドだけで使う。使い終わったら <see cref="Dispose"/>。
/// </summary>
public sealed class HierarchyViewModel : ObservableObject, IDisposable
{
    private readonly SceneDocument _document;
    private readonly SelectionService _selection;
    private readonly UndoStack? _undo;
    private readonly Dictionary<EntityId, HierarchyRowViewModel> _rows = [];
    private readonly ObservableCollection<HierarchyRowViewModel> _visible = [];
    private readonly HierarchyRowViewModel _sceneRow;
    private readonly ISceneRowSource? _scenes;
    private readonly SceneDocument? _edited;
    private readonly Dictionary<EntityId, bool>? _expansionMemory;
    // 見出しの行は、番号ごとに使い回す（画面の行の入れ物を作り直さないため）。
    private readonly Dictionary<int, HierarchyRowViewModel> _sceneRows = [];
    private int _suspendRefresh;
    private string _searchText = "";
    private HierarchySearchQuery _query = new("");
    private EntityId? _anchor;
    private Func<string, bool>? _prefabExists;

    /// <param name="undo">ドラッグ＆ドロップの Undo 先。渡さないときは、ドロップできない（<see cref="Drop"/> が null）。</param>
    /// <param name="scenes">渡すと、シーンの行の代わりに、見出しごとの行を出す（再生中の木）。</param>
    /// <param name="edited">渡すと、ドロップ、コマンド、名前の確定を、<paramref name="document"/> でなくこちらに書く。
    /// こちらに無いエンティティでは、名前の入力を始めない。</param>
    /// <param name="expansionMemory">渡すと、行の開閉を ID で覚え、行を作り直しても同じ開閉にする。消えたエンティティの値も残す。</param>
    public HierarchyViewModel(
        SceneDocument document, SelectionService selection, UndoStack? undo = null,
        ISceneRowSource? scenes = null, SceneDocument? edited = null, Dictionary<EntityId, bool>? expansionMemory = null)
    {
        ArgumentNullException.ThrowIfNull(document);
        ArgumentNullException.ThrowIfNull(selection);
        _document = document;
        _selection = selection;
        _undo = undo;
        _scenes = scenes;
        _edited = edited;
        _expansionMemory = expansionMemory;
        var target = edited ?? document;
        Drop = undo is null ? null : new HierarchyDrop(target, undo);
        Commands = undo is null ? null : new HierarchyCommands(target, selection, undo, this);
        _sceneRow = new HierarchyRowViewModel(default, SceneRowName(), isSceneRow: true)
        {
            IconKey = HierarchyRowViewModel.SceneIconKey,
            IsActiveScene = true,
        };
        VisibleRows = new ReadOnlyObservableCollection<HierarchyRowViewModel>(_visible);
        OpenPrefabCommand = new RelayCommand<HierarchyRowViewModel>(row => OpenPrefab(row));

        RebuildRows();
        _document.Changed += OnDocumentChanged;
        _document.MetadataChanged += OnMetadataChanged;
        _selection.Changed += OnSelectionChanged;
        if (_scenes is not null)
        {
            _scenes.ScenesChanged += OnScenesChanged;
        }
        if (_edited is not null)
        {
            _edited.Changed += OnEditedChanged;
            _edited.MetadataChanged += OnMetadataChanged;
        }
    }

    /// <summary>行のドラッグ＆ドロップ。Undo の履歴を渡さなかったときは null。</summary>
    public HierarchyDrop? Drop { get; }

    /// <summary>
    /// Project から落とされたモデルを作る。ランタイムとアセットの GUID の表に要るので、作ったあとに、組み立てる側（MainWindow）が渡す。
    /// 渡していないあいだ（ランタイムの無い環境、テスト）は、Project からのドロップを受けない。
    /// </summary>
    public HierarchyDropHandler? ModelDrop { get; set; }

    /// <summary>Prefab Mode。開いている間は、シーンの行を出さない（一覧は、開いた Prefab の中身だけ）。null のときは、Prefab を開けない。</summary>
    public PrefabStage? PrefabStage { get; set; }

    /// <summary>行の右端の矢印。インスタンスの行で、元の Prefab を Prefab Mode で開く。</summary>
    public IRelayCommand<HierarchyRowViewModel> OpenPrefabCommand { get; }

    /// <summary>行のエンティティの元の Prefab を Prefab Mode で開く。インスタンスでない行、シーンの行、開けなかったときは false。</summary>
    public bool OpenPrefab(HierarchyRowViewModel? row)
    {
        return row is { IsSceneRow: false } && PrefabStage is { } stage
            && _document.Find(row.Id)?.PrefabLink is { } link && stage.OpenGuid(link.Instance.SourcePrefab);
    }

    /// <summary>
    /// 元の Prefab（GUID 32 桁）がプロジェクトにあるかを答える。アセットの GUID の表に要るので、作ったあとに、組み立てる側（MainWindow）が渡す。
    /// 渡していないあいだは、あるものとして扱う（赤い名前にしない）。入れると、すべての行を決め直す。
    /// </summary>
    public Func<string, bool>? PrefabExists
    {
        get => _prefabExists;
        set
        {
            _prefabExists = value;
            RefreshPrefabStates();
        }
    }

    /// <summary>すべての行の Prefab の見え方を決め直す（元の Prefab がプロジェクトから消えた、戻ったあとに呼ぶ）。</summary>
    public void RefreshPrefabStates()
    {
        foreach (var pair in _rows)
        {
            if (_document.Find(pair.Key) is { } entity)
            {
                ApplyPrefabState(pair.Value, entity);
            }
        }
    }

    /// <summary>
    /// 名前の変更、複製、削除のコマンド。Edit メニュー、右クリックのメニュー、ショートカットが同じものを呼ぶ。
    /// Undo の履歴を渡さなかったときは null。
    /// </summary>
    public HierarchyCommands? Commands { get; }

    /// <summary>名前を入力中の行。無ければ null。</summary>
    public HierarchyRowViewModel? EditingRow { get; private set; }

    /// <summary>入力中の行があれば、入力を確定する（フォーカスが外れたとき、別の操作に移るとき）。</summary>
    public void CommitEditing()
    {
        EditingRow?.CommitRename();
    }

    /// <summary>エンティティの名前の入力を始める。行が無い、または見えていない（検索で外れた、閉じた親の中）ときは何もしない。</summary>
    public void BeginRename(EntityId id)
    {
        if (_edited?.Contains(id) != false && _rows.TryGetValue(id, out var row) && _visible.Contains(row))
        {
            row.BeginRename();
        }
    }

    /// <summary>見えている行を、上から順に平らに並べたもの。先頭はシーンの行。展開した親の子だけが入る（検索中は、当てはまる行だけ）。</summary>
    public ReadOnlyObservableCollection<HierarchyRowViewModel> VisibleRows { get; }

    /// <summary>
    /// 検索の文字。空白で区切った語（名前の一部、<c>t:Light</c> のような種類）をすべて満たすエンティティだけを、
    /// 字下げなしの平らな一覧で出す（祖先の行は出さない。Unity と同じ）。一覧の中でも選択と、リネームなどの操作はできる。
    /// 空（空白だけを含む）に戻すとツリーに戻り、選択したエンティティの祖先をすべて開く。
    /// </summary>
    public string SearchText
    {
        get => _searchText;
        set
        {
            value ??= "";
            if (!SetProperty(ref _searchText, value))
            {
                return;
            }
            var wasSearching = !_query.IsEmpty;
            _query = new HierarchySearchQuery(value);
            if (wasSearching && _query.IsEmpty)
            {
                ExpandAncestorsOfSelection();
            }
            RefreshVisible();
        }
    }

    /// <summary>主の選択の行。選んでいない、または検索で見えていない行でも、エンティティがあれば返す。</summary>
    public HierarchyRowViewModel? PrimaryRow => CurrentRow();

    /// <summary>いま選んでいるエンティティ（選んだ順）。ドラッグ＆ドロップが、動かすものを決めるのに読む。</summary>
    public IReadOnlyList<EntityId> SelectedIds => _selection.Selected;

    /// <summary>行を探す。無ければ null（シーンの行は探せない）。</summary>
    public HierarchyRowViewModel? FindRow(EntityId id)
    {
        return _rows.GetValueOrDefault(id);
    }

    public void Dispose()
    {
        _document.Changed -= OnDocumentChanged;
        _document.MetadataChanged -= OnMetadataChanged;
        _selection.Changed -= OnSelectionChanged;
        if (_scenes is not null)
        {
            _scenes.ScenesChanged -= OnScenesChanged;
        }
        if (_edited is not null)
        {
            _edited.Changed -= OnEditedChanged;
            _edited.MetadataChanged -= OnMetadataChanged;
        }
    }

    // ---- 開閉 ----

    /// <summary>すべてのエンティティを開く（子孫の行がすべて見える）。</summary>
    public void ExpandAll()
    {
        SetExpanded(null, true);
    }

    /// <summary>すべてのエンティティを閉じる（根だけが見える）。</summary>
    public void CollapseAll()
    {
        SetExpanded(null, false);
    }

    /// <summary>
    /// <paramref name="id"/> とその子孫を、まとめて開く／閉じる。null ならシーンのすべて。
    /// 画面の Alt+右矢印／Alt+左矢印が使う。
    /// </summary>
    public void SetExpanded(EntityId? id, bool expanded)
    {
        _suspendRefresh++;
        try
        {
            if (id is { } start)
            {
                foreach (var entity in Subtree(start))
                {
                    if (_rows.TryGetValue(entity, out var row))
                    {
                        row.IsExpanded = expanded;
                    }
                }
            }
            else
            {
                foreach (var row in _rows.Values)
                {
                    row.IsExpanded = expanded;
                }
            }
        }
        finally
        {
            _suspendRefresh--;
        }
        RefreshVisible();
    }

    /// <summary>
    /// 覚える値と、もうある行の開閉を、まとめて合わせる（行の並びの作り直しは 1 回）。行の無い ID は、覚えるだけ。
    /// 開閉の控えを渡していなければ、もうある行だけに効く。
    /// </summary>
    public void ApplyExpansion(IReadOnlyDictionary<EntityId, bool> expansion)
    {
        ArgumentNullException.ThrowIfNull(expansion);
        _suspendRefresh++;
        try
        {
            foreach (var (id, expanded) in expansion)
            {
                if (_expansionMemory is not null)
                {
                    _expansionMemory[id] = expanded;
                }
                if (_rows.TryGetValue(id, out var row))
                {
                    row.IsExpanded = expanded;
                }
            }
        }
        finally
        {
            _suspendRefresh--;
        }
        RefreshVisible();
    }

    // ---- 選択 ----

    /// <summary>
    /// 行をクリックしたときの選択（Unity と同じ）。修飾キーなしは、その行だけを選ぶ。Ctrl は、1 つずつ足し外し（外すと主は残りの最後）。
    /// Shift は、最後に Ctrl なしか Ctrl でクリックした行（基点）から、見えている行の範囲をまとめて選ぶ（基点は変えない）。
    /// Ctrl と Shift は、範囲を今の選択に足す。基点が見えていないときの Shift は、Ctrl の有無で、足し外しか、その行だけの選択になる。
    /// </summary>
    public void Click(EntityId id, ClickModifiers modifiers)
    {
        if (!_document.Contains(id))
        {
            return;
        }

        var current = _selection.Selected;
        if (modifiers.HasFlag(ClickModifiers.Shift) && RangeFromAnchor(id) is { } range)
        {
            var ids = modifiers.HasFlag(ClickModifiers.Ctrl) ? [.. current, .. range] : range;
            _selection.Set(ids, id);
            return;
        }

        _anchor = id;
        if (modifiers.HasFlag(ClickModifiers.Ctrl))
        {
            _selection.Toggle(id);
            return;
        }
        _selection.Set([id], id);
    }

    /// <summary>何も選ばない（シーンの行をクリックしたとき）。</summary>
    public void ClearSelection()
    {
        _anchor = null;
        _selection.Set([], null);
    }

    /// <summary>
    /// 見えている行の中で、主の選択の行から <paramref name="delta"/> 行ずらした行を選ぶ（上下の矢印キー。端で止まる）。
    /// 主の選択が無い（見えていない）ときは、先頭（delta が正）か末尾（負）の行を選ぶ。
    /// <paramref name="extend"/> が真なら、基点から範囲を選ぶ（Shift）。
    /// </summary>
    public void MoveSelection(int delta, bool extend)
    {
        var entityRows = EntityRows();
        if (entityRows.Count == 0)
        {
            return;
        }
        var current = _selection.Primary is { } primary ? entityRows.FindIndex(row => row.Id == primary) : -1;
        var target = current < 0 ? (delta >= 0 ? 0 : entityRows.Count - 1) : Math.Clamp(current + delta, 0, entityRows.Count - 1);
        Click(entityRows[target].Id, extend ? ClickModifiers.Shift : ClickModifiers.None);
    }

    /// <summary>先頭（<paramref name="last"/> が偽）か末尾の行を選ぶ（Home、End）。</summary>
    public void MoveSelectionToEdge(bool last, bool extend)
    {
        var entityRows = EntityRows();
        if (entityRows.Count > 0)
        {
            Click(entityRows[last ? ^1 : 0].Id, extend ? ClickModifiers.Shift : ClickModifiers.None);
        }
    }

    /// <summary>右矢印キー。主の選択の行が、閉じていれば開く。開いていれば、最初の子を選ぶ。</summary>
    public void ExpandOrEnter()
    {
        if (CurrentRow() is not { HasChildren: true } row || !_query.IsEmpty)
        {
            return;
        }
        if (!row.IsExpanded)
        {
            row.IsExpanded = true;
        }
        else if (_document.Find(row.Id)?.Children is [var first, ..])
        {
            Click(first, ClickModifiers.None);
        }
    }

    /// <summary>左矢印キー。主の選択の行が、開いていれば閉じる。閉じている（子が無い）ときは、親を選ぶ。</summary>
    public void CollapseOrLeave()
    {
        if (CurrentRow() is not { } row)
        {
            return;
        }
        if (row.HasChildren && row.IsExpanded && _query.IsEmpty)
        {
            row.IsExpanded = false;
        }
        else if (_document.Find(row.Id)?.Parent is { } parent && _query.IsEmpty)
        {
            Click(parent, ClickModifiers.None);
        }
    }

    /// <summary>見えているエンティティの行をすべて選ぶ（Ctrl+A）。</summary>
    public void SelectAllVisible()
    {
        var entityRows = EntityRows();
        _anchor = entityRows.Count > 0 ? entityRows[0].Id : null;
        _selection.Set([.. entityRows.Select(row => row.Id)], entityRows.Count > 0 ? entityRows[^1].Id : null);
    }

    // ---- 変更の受け取り ----

    private void OnDocumentChanged(object? sender, SceneChangedEventArgs e)
    {
        if (e.Changes.Any(change => change is DocumentReplaced))
        {
            RebuildRows();
            RefreshSceneRow();
            return;
        }

        var structural = false;
        var prefabLinks = false;
        foreach (var change in e.Changes)
        {
            switch (change)
            {
                case EntityCreated created:
                    if (_document.Find(created.Id) is { } entity)
                    {
                        _rows[created.Id] = CreateRow(entity);
                        structural = true;
                    }
                    break;
                case EntityDestroyed destroyed:
                    if (_rows.Remove(destroyed.Id, out var removedRow))
                    {
                        DetachRow(removedRow);
                        structural = true;
                    }
                    if (_anchor == destroyed.Id)
                    {
                        _anchor = null;
                    }
                    break;
                case EntityReparented reparented:
                    RefreshActive(reparented.Id);
                    if (FindRow(reparented.Id) is { } movedRow && _document.Find(reparented.Id) is { } movedEntity)
                    {
                        ApplyPrefabState(movedRow, movedEntity);
                    }
                    structural = true;
                    break;
                case PrefabLinkChanged:
                    prefabLinks = true;
                    break;
                case ComponentAdded or ComponentRemoved:
                    var changedId = change is ComponentAdded added ? added.Id : ((ComponentRemoved)change).Id;
                    if (_rows.TryGetValue(changedId, out var changedRow) && _document.Find(changedId) is { } changedEntity)
                    {
                        changedRow.IconKey = IconKeyOf(changedEntity);
                    }
                    structural |= !_query.IsEmpty;   // 検索中は、種類の語で当てはまるかが変わる
                    break;
                case FieldsChanged { TypeName: EntityInfoView.TypeName } fields:
                    // 1 回の SetFields で isActive と name が同時に変わることがあるので、独立に見る。
                    if (fields.Paths.Contains("isActive"))
                    {
                        RefreshActive(fields.Id);
                    }
                    if (fields.Paths.Contains("name") && _rows.TryGetValue(fields.Id, out var row) && _document.Find(fields.Id) is { } renamed)
                    {
                        row.Name = NameOf(renamed);
                        structural |= !_query.IsEmpty;
                    }
                    break;
                default:
                    break;
            }
        }
        if (prefabLinks)
        {
            // 子の見え方（根か中か）は親のつながりで決まるので、行ごとでなく、まとめて決め直す。
            RefreshPrefabStates();
        }
        if (structural)
        {
            RefreshVisible();
        }
        RefreshSceneRow();
    }

    // 検索を消してツリーに戻るとき、選択したエンティティが見えるよう、祖先をすべて開く。
    private void ExpandAncestorsOfSelection()
    {
        foreach (var id in _selection.Selected)
        {
            for (var parent = _document.Find(id)?.Parent; parent is { } ancestor; parent = _document.Find(ancestor)?.Parent)
            {
                if (_rows.TryGetValue(ancestor, out var row) && !row.IsExpanded)
                {
                    _suspendRefresh++;
                    try
                    {
                        row.IsExpanded = true;
                    }
                    finally
                    {
                        _suspendRefresh--;
                    }
                }
            }
        }
    }

    private void OnMetadataChanged(object? sender, EventArgs e)
    {
        RefreshSceneRow();
    }

    private void OnSelectionChanged(object? sender, EventArgs e)
    {
        var selected = _selection.Selected.ToHashSet();
        foreach (var row in _rows.Values)
        {
            row.IsSelected = selected.Contains(row.Id);
        }
    }

    private void OnScenesChanged()
    {
        RefreshSceneRow();
        RefreshVisible();
    }

    // 未保存の印だけが変わるので、見出しの名前だけを直す。
    private void OnEditedChanged(object? sender, SceneChangedEventArgs e)
    {
        RefreshSceneRow();
    }

    private void OnRowExpandedChanged(HierarchyRowViewModel row)
    {
        if (_expansionMemory is not null)
        {
            _expansionMemory[row.Id] = row.IsExpanded;
        }
        if (_suspendRefresh == 0 && _query.IsEmpty)
        {
            RefreshVisible();
        }
    }

    // ---- 行の組み立て ----

    private void RebuildRows()
    {
        foreach (var row in _rows.Values)
        {
            DetachRow(row);
        }
        _rows.Clear();
        _anchor = null;
        foreach (var entity in _document.Entities())
        {
            _rows[entity.Id] = CreateRow(entity);
        }
        RefreshVisible();
    }

    // 根か中かは、親が同じインスタンスに入っているかで決める（入れ子の Prefab の根は、親と別のインスタンスなので、根になる）。
    private PrefabState PrefabStateOf(EntityData entity)
    {
        if (entity.PrefabLink is not { } link)
        {
            return PrefabState.None;
        }
        if (_prefabExists?.Invoke(link.Instance.SourcePrefab) == false)
        {
            return PrefabState.Missing;
        }
        var parentInstance = entity.Parent is { } parent ? _document.Find(parent)?.PrefabLink?.Instance : null;
        return ReferenceEquals(parentInstance, link.Instance) ? PrefabState.Inside : PrefabState.Root;
    }

    private void ApplyPrefabState(HierarchyRowViewModel row, EntityData entity)
    {
        row.PrefabState = PrefabStateOf(entity);
        row.IsAddedToPrefab = PrefabOverrides.IsAddedChild(entity, entity.Parent is { } parent ? _document.Find(parent) : null);
    }

    private HierarchyRowViewModel CreateRow(EntityData entity)
    {
        // 根は、最初から開く（Unity の Hierarchy のシーンの直下と同じ見え方）。子は閉じる。
        var expanded = _expansionMemory is not null && _expansionMemory.TryGetValue(entity.Id, out var remembered)
            ? remembered
            : entity.Parent is null;
        var row = new HierarchyRowViewModel(entity.Id, NameOf(entity)) { IsExpanded = expanded };
        row.IsSelected = _selection.Selected.Contains(entity.Id);
        row.IsActive = IsActiveWithAncestors(entity);
        ApplyPrefabState(row, entity);
        row.IconKey = IconKeyOf(entity);
        row.ExpandedChanged += OnRowExpandedChanged;
        row.EditingStarting += OnRowEditingStarting;
        row.RenameRequested += OnRowRenameRequested;
        row.PropertyChanged += OnRowPropertyChanged;
        return row;
    }

    // 消えた（作り直す）行の、イベントの結びを外し、入力中なら取りやめる。
    private void DetachRow(HierarchyRowViewModel row)
    {
        row.ExpandedChanged -= OnRowExpandedChanged;
        row.EditingStarting -= OnRowEditingStarting;
        row.RenameRequested -= OnRowRenameRequested;
        row.PropertyChanged -= OnRowPropertyChanged;
        if (ReferenceEquals(EditingRow, row))
        {
            row.CancelRename();
            EditingRow = null;
        }
    }

    // 入力できる行は 1 つだけ。別の行の入力を始めるときは、先の行を確定する。
    private void OnRowEditingStarting(HierarchyRowViewModel row)
    {
        EditingRow?.CommitRename();
    }

    private void OnRowPropertyChanged(object? sender, System.ComponentModel.PropertyChangedEventArgs e)
    {
        if (e.PropertyName == nameof(HierarchyRowViewModel.IsEditing) && sender is HierarchyRowViewModel row)
        {
            EditingRow = row.IsEditing ? row : (ReferenceEquals(EditingRow, row) ? null : EditingRow);
        }
    }

    // 名前の確定は、EntityInfo の name の SetFieldsCommand 1 回（Undo の履歴が無いときは、積まずに直接書く）。
    private void OnRowRenameRequested(HierarchyRowViewModel row, string name)
    {
        var target = _edited ?? _document;
        if (target.Find(row.Id)?.FindComponent(EntityInfoView.TypeName) is null)
        {
            return;
        }
        var command = SetFieldsCommand.Create(target, row.Id, EntityInfoView.TypeName, ("name", JsonValue.Create(name)));
        if (_undo is null)
        {
            command.Do();
        }
        else
        {
            _undo.Execute(command);
        }
    }

    // 自分と祖先がすべて有効か。
    private bool IsActiveWithAncestors(EntityData entity)
    {
        for (EntityData? current = entity; current is not null; current = current.Parent is { } parent ? _document.Find(parent) : null)
        {
            if (!IsEntityActive(current))
            {
                return false;
            }
        }
        return true;
    }

    private static bool IsEntityActive(EntityData entity)
    {
        return entity.FindComponent(EntityInfoView.TypeName) is not { } info || new EntityInfoView(info).IsActive;
    }

    // そのエンティティと子孫の行の IsActive を直す（有効の変更と親の変更のとき。祖先の結果を下に渡し、祖先をたどり直さない）。
    private void RefreshActive(EntityId id)
    {
        if (_document.Find(id) is not { } entity)
        {
            return;
        }
        RefreshActive(entity, entity.Parent is { } parent && _document.Find(parent) is { } parentEntity ? IsActiveWithAncestors(parentEntity) : true);
    }

    private void RefreshActive(EntityData entity, bool parentActive)
    {
        var active = parentActive && IsEntityActive(entity);
        if (_rows.TryGetValue(entity.Id, out var row))
        {
            row.IsActive = active;
        }
        foreach (var childId in entity.Children)
        {
            if (_document.Find(childId) is { } child)
            {
                RefreshActive(child, active);
            }
        }
    }

    private void RefreshSceneRow()
    {
        if (_scenes is null)
        {
            _sceneRow.Name = SceneRowName();
            return;
        }
        foreach (var scene in _scenes.Scenes)
        {
            SceneRowOf(scene);
        }
    }

    /// <summary>読み込み中と、閉じている途中の見出しの、名前の後ろに付ける字。</summary>
    public const string NotLoadedSuffix = " (not loaded)";

    // 見出しの行を、番号で引く（無ければ作る）。名前と見た目を、いまの値に合わせる。
    private HierarchyRowViewModel SceneRowOf(PlaySceneItem scene)
    {
        if (!_sceneRows.TryGetValue(scene.Handle, out var row))
        {
            row = new HierarchyRowViewModel(default, "", isSceneRow: true) { IconKey = HierarchyRowViewModel.SceneIconKey };
            _sceneRows[scene.Handle] = row;
        }
        var name = scene.Name.Length == 0 ? SceneDocument.UntitledName : scene.Name;
        // 未保存の印は、始めのシーン（編集中のシーンから作ったもの）だけに付ける。読み直したシーンは、保存した中身のため。
        if (scene.Handle == 0 && _edited?.IsDirty == true)
        {
            name += "*";
        }
        row.Name = scene.IsLoaded ? name : name + NotLoadedSuffix;
        row.IsActiveScene = scene.IsActive;
        row.IsActive = scene.IsLoaded;
        return row;
    }

    private string SceneRowName()
    {
        return _document.IsDirty ? _document.DisplayName + "*" : _document.DisplayName;
    }

    // 種類のアイコンを決めるコンポーネント。前にあるものが先。足すときは、HierarchyPanel.xaml の字形にも 1 行足す。
    private static readonly string[] IconComponents = ["Camera", "Light", "Volume", "SkinnedMeshRenderer", "MeshRenderer"];

    private static string IconKeyOf(EntityData entity)
    {
        return Array.Find(IconComponents, type => entity.FindComponent(type) is not null) ?? HierarchyRowViewModel.EntityIconKey;
    }

    private static string NameOf(EntityData entity)
    {
        return entity.FindComponent(EntityInfoView.TypeName) is { } info ? new EntityInfoView(info).Name : string.Empty;
    }

    /// <summary>見える行の並びを作り直し、いまの <see cref="VisibleRows"/> を、行の追加、削除、移動の最小の変更で合わせる。</summary>
    private void RefreshVisible()
    {
        var desired = new List<HierarchyRowViewModel>(_rows.Count + 1);
        if (_query.IsEmpty)
        {
            if (_scenes is not null)
            {
                // Prefab Mode のあいだも出す。そのあいだに届いた変化で、見出しが消えたままにならないようにするため。
                foreach (var scene in _scenes.Scenes)
                {
                    desired.Add(SceneRowOf(scene));
                    AppendTree(desired, _document.Roots.Where(root => _scenes.SceneOf(root) == scene.Handle));
                }
                var live = _scenes.Scenes.Select(scene => scene.Handle).ToHashSet();
                foreach (var handle in _sceneRows.Keys.Where(handle => !live.Contains(handle)).ToList())
                {
                    _sceneRows.Remove(handle);
                }
            }
            else
            {
                if (PrefabStage?.IsOpen != true)
                {
                    desired.Add(_sceneRow);   // 検索中はシーンの行も出さず、一致が 0 件なら一覧は空
                }
                AppendTree(desired, _document.Roots);
            }
        }
        else
        {
            foreach (var entity in _document.Entities())
            {
                var row = _rows[entity.Id];
                if (_query.Matches(entity))
                {
                    row.Depth = 0;
                    row.HasChildren = entity.Children.Count > 0;
                    row.ShowExpander = false;
                    desired.Add(row);
                }
            }
        }
        SyncVisible(desired);
    }

    // 深さ優先。深い階層でスタックを使い切らないよう、明示のスタックで回す。
    private void AppendTree(List<HierarchyRowViewModel> desired, IEnumerable<EntityId> roots)
    {
        var pending = new Stack<(EntityId Id, int Depth)>();
        foreach (var root in roots.Reverse())
        {
            pending.Push((root, 0));
        }
        while (pending.Count > 0)
        {
            var (id, depth) = pending.Pop();
            var row = _rows[id];
            var entity = _document.Find(id)!;
            row.Depth = depth;
            row.HasChildren = entity.Children.Count > 0;
            row.ShowExpander = row.HasChildren;
            desired.Add(row);
            if (row.HasChildren && row.IsExpanded)
            {
                foreach (var child in entity.Children.Reverse())
                {
                    pending.Push((child, depth + 1));
                }
            }
        }
    }

    private void SyncVisible(List<HierarchyRowViewModel> desired)
    {
        var wanted = new HashSet<HierarchyRowViewModel>(desired);
        for (var i = _visible.Count - 1; i >= 0; i--)
        {
            if (!wanted.Contains(_visible[i]))
            {
                _visible.RemoveAt(i);
            }
        }
        for (var i = 0; i < desired.Count; i++)
        {
            if (i < _visible.Count && ReferenceEquals(_visible[i], desired[i]))
            {
                continue;
            }
            var existing = IndexOfRow(desired[i], i + 1);
            if (existing >= 0)
            {
                _visible.Move(existing, i);
            }
            else
            {
                _visible.Insert(i, desired[i]);
            }
        }
    }

    private int IndexOfRow(HierarchyRowViewModel row, int from)
    {
        for (var i = from; i < _visible.Count; i++)
        {
            if (ReferenceEquals(_visible[i], row))
            {
                return i;
            }
        }
        return -1;
    }

    // ---- 補助 ----

    private List<HierarchyRowViewModel> EntityRows()
    {
        return [.. _visible.Where(row => !row.IsSceneRow)];
    }

    private HierarchyRowViewModel? CurrentRow()
    {
        return _selection.Primary is { } primary ? _rows.GetValueOrDefault(primary) : null;
    }

    /// <summary>基点から <paramref name="id"/> までの、見えているエンティティの行（上から順）。基点か行が見えていなければ null。</summary>
    private List<EntityId>? RangeFromAnchor(EntityId id)
    {
        if (_anchor is not { } anchor)
        {
            return null;
        }
        var rows = EntityRows();
        var from = rows.FindIndex(row => row.Id == anchor);
        var to = rows.FindIndex(row => row.Id == id);
        if (from < 0 || to < 0)
        {
            return null;
        }
        var (first, last) = from <= to ? (from, to) : (to, from);
        return [.. rows.GetRange(first, last - first + 1).Select(row => row.Id)];
    }

    private IEnumerable<EntityId> Subtree(EntityId start)
    {
        var pending = new Stack<EntityId>();
        pending.Push(start);
        while (pending.Count > 0)
        {
            var id = pending.Pop();
            yield return id;
            if (_document.Find(id) is { } entity)
            {
                foreach (var child in entity.Children)
                {
                    pending.Push(child);
                }
            }
        }
    }
}

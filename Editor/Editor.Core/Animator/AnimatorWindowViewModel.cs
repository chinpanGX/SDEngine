using System.Collections.ObjectModel;
using CommunityToolkit.Mvvm.ComponentModel;
using SDEngine.Editor.Core.Assets;
using SDEngine.Editor.Core.Data;
using SDEngine.Editor.Core.Inspector;
using SDEngine.Editor.Core.Inspector.Animator;
using SDEngine.Editor.Core.Layout;
using SDEngine.Editor.Core.Project;
using SDEngine.Editor.Core.Registration;
using SDEngine.Editor.Core.Selection;
using SDEngine.Editor.Core.Sync;
using SDEngine.Editor.Core.Undo;

namespace SDEngine.Editor.Core.Animator;

/// <summary>
/// Animator のパネル。最後に選んだ Animator Controller を出し続ける。ほかの種類のアセットを選んでも、選択を外しても替えない。
/// 編集は、どれも Undo 1 回で戻る。箱、行、矢印、木の図の箱の選択は、どれか 1 つだけが値を持つ。UI スレッドだけで使う。
/// </summary>
[EditorPanel(PanelIds.Animator, "Animator")]
public sealed partial class AnimatorWindowViewModel : ObservableObject, IDisposable
{
    private readonly OpenAssetDocuments? _documents;
    private readonly UndoStack _undo;
    private readonly AssetSelectionService? _assetSelection;
    private readonly Func<string, string>? _fullPath;
    private readonly SelectionService? _selection;
    private readonly AssetReferenceCatalog? _assets;
    private readonly Action<AnimatorGraphInspectorViewModel?>? _showInspector;
    private AnimatorControllerDocument? _document;
    private string _message = string.Empty;
    private AnimatorParameterRowViewModel? _selectedParameter;
    private AnimatorNodeViewModel? _selectedNode;
    private AnimatorEdge? _selectedEdge;
    private IReadOnlyList<AnimatorEdge> _edges = [];
    // 遷移を作る途中の、元の箱。途中でなければ null。
    private TransitionOwner? _transitionOwner;

    /// <summary>登録の検査用。文書を開かない。</summary>
    public AnimatorWindowViewModel()
    {
        _undo = new UndoStack();
    }

    /// <param name="fullPath">選択の相対パスを、絶対パスに直す。</param>
    /// <param name="selection">エンティティの選択。1 つでも選ばれたら、図の選択を外す。</param>
    /// <param name="assets">Motion の名前を引く窓口。null のときは、名前の代わりに GUID を出す。</param>
    /// <param name="showInspector">図の選択に合う Inspector を出す。null で消す。渡したものは、受け取った側が Dispose する。</param>
    /// <param name="scene">選んだエンティティの Animator を引く。</param>
    /// <param name="pathOfGuid">Controller の GUID から、相対パスを引く。null のときは、エンティティを選んでも表示を替えず、強調も出さない。</param>
    /// <param name="live">再生中の値。このクラスは破棄しない。</param>
    /// <param name="playEntity">再生中だけあるエンティティの Animator を引く。null のときは、編集中のシーンだけを見る。</param>
    public AnimatorWindowViewModel(
        OpenAssetDocuments documents, UndoStack undo, AssetSelectionService assetSelection, Func<string, string> fullPath,
        SelectionService selection, AssetReferenceCatalog? assets, Action<AnimatorGraphInspectorViewModel?> showInspector,
        SceneDocument scene, Func<string, string?>? pathOfGuid, AnimatorLiveState live, PlayEntityStore? playEntity = null)
    {
        _scene = scene;
        _pathOfGuid = pathOfGuid;
        _live = live;
        _live.PropertyChanged += OnLiveChanged;
        _playEntity = playEntity;
        if (_playEntity is not null)
        {
            _playEntity.TargetChanged += ShowPrimary;
            _playEntity.ValuesChanged += ShowPrimary;
        }
        _documents = documents;
        _undo = undo;
        _assetSelection = assetSelection;
        _fullPath = fullPath;
        _selection = selection;
        _assets = assets;
        _showInspector = showInspector;
        _selection.Changed += OnSelectionChanged;
        _assetSelection.Changed += OnAssetSelectionChanged;
        _documents.AnimatorControllerClosed += OnControllerClosed;
        // 起動の引数での選択は、このクラスを作るより前に入るので、Changed だけでは受け取れない。
        ShowSelected();
        ShowPrimary();
    }

    public AnimatorControllerDocument? Document => _document;

    /// <summary>ファイル名。表示中のものが無ければ空。</summary>
    public string Title => _document?.Path is { } path ? Path.GetFileName(path) : string.Empty;

    /// <summary>断った理由。次に成功した操作で空に戻る。</summary>
    public string Message
    {
        get => _message;
        private set => SetProperty(ref _message, value);
    }

    public ObservableCollection<AnimatorParameterRowViewModel> Parameters { get; } = [];

    public ObservableCollection<AnimatorNodeViewModel> Nodes { get; } = [];

    public IReadOnlyList<AnimatorEdge> Edges
    {
        get => _edges;
        private set => SetProperty(ref _edges, value);
    }

    public AnimatorGraphViewport Viewport { get; } = new();

    public bool IsMakingTransition => _transitionOwner is not null;

    public AnimatorParameterRowViewModel? SelectedParameter
    {
        get => _selectedParameter;
        set
        {
            if (value is null)
            {
                SetProperty(ref _selectedParameter, null);
                return;
            }
            Select(value, null, null);
        }
    }

    /// <summary>遷移を作る途中に箱を入れると、その箱を行き先にする。入れた箱が選ばれるとは限らない。</summary>
    public AnimatorNodeViewModel? SelectedNode
    {
        get => _selectedNode;
        set
        {
            if (value is null)
            {
                SetProperty(ref _selectedNode, null);
                UpdateInspector();
                return;
            }
            if (_transitionOwner is { } owner)
            {
                CompleteTransition(owner, value);
                // 入れた箱と違う箱を選ぶことがあるので、画面に読み直させる。
                OnPropertyChanged();
                return;
            }
            Select(null, value, null);
            if (value.Kind == AnimatorNodeKind.Exit)
            {
                // Exit には Inspector が無い。外さないと、前に選んだものの Inspector が残る。
                _selection?.Clear();
                _assetSelection?.Clear();
            }
        }
    }

    public AnimatorEdge? SelectedEdge
    {
        get => _selectedEdge;
        set
        {
            if (value is null)
            {
                SetProperty(ref _selectedEdge, null);
                UpdateInspector();
                return;
            }
            EndTransition();
            Select(null, null, value);
        }
    }

    public void Dispose()
    {
        if (_live is not null)
        {
            _live.PropertyChanged -= OnLiveChanged;
        }
        if (_playEntity is not null)
        {
            _playEntity.TargetChanged -= ShowPrimary;
            _playEntity.ValuesChanged -= ShowPrimary;
        }
        if (_assetSelection is not null)
        {
            _assetSelection.Changed -= OnAssetSelectionChanged;
        }
        if (_selection is not null)
        {
            _selection.Changed -= OnSelectionChanged;
        }
        if (_documents is not null)
        {
            _documents.AnimatorControllerClosed -= OnControllerClosed;
        }
        if (_document is not null)
        {
            _document.Changed -= OnDocumentChanged;
        }
    }

    /// <summary>再生中と一時停止中は、何もしない。</summary>
    public void AddParameter(AnimatorParameterType type)
    {
        if (!CanAddParameter || _document is null)
        {
            return;
        }
        var name = AnimatorControllerEdit.MakeUniqueName($"New {type}", _document.Data.Parameters.Select(parameter => parameter.Name));
        var added = new AnimatorParameterData { Name = name, Type = type };
        if (Edit("Add Parameter", data => AnimatorControllerEdit.AddParameter(data, added)))
        {
            var row = Parameters.Single(parameter => parameter.Name == name);
            SelectedParameter = row;
            row.IsRenaming = true;
        }
    }

    /// <param name="position">箱の左上。null なら、見えている範囲の中央の点。ほかの箱と重なっても、ずらさない。</param>
    public void AddState(GraphPosition? position = null)
    {
        if (_document is null)
        {
            return;
        }
        CancelTransition();
        var state = new AnimatorStateData
        {
            FileId = _document.NewFileId(),
            Name = AnimatorControllerEdit.MakeUniqueName("New State", _document.Data.States.Select(other => other.Name)),
            Position = position ?? Viewport.ToGraph(Viewport.Width / 2, Viewport.Height / 2),
        };
        Edit("Add State", data => AnimatorControllerEdit.AddState(data, state));
    }

    public void SetSelectedAsDefault()
    {
        if (_document is null || _selectedNode is not { Kind: AnimatorNodeKind.State, FileId: var state } || _document.Data.DefaultState == state)
        {
            return;
        }
        Edit("Set Default State", data => AnimatorControllerEdit.SetDefaultState(data, state));
    }

    /// <summary>選んでいる箱から始める。始めると、選択は null になる。次に同じ箱を選んでも、選択の変更として届くようにするため。</summary>
    public void BeginTransition()
    {
        if (_document is null || _selectedNode is not { } node || node.Kind == AnimatorNodeKind.Exit)
        {
            return;
        }
        _transitionOwner = node.Kind switch
        {
            AnimatorNodeKind.AnyState => TransitionOwner.AnyState,
            AnimatorNodeKind.Entry => TransitionOwner.Entry,
            _ => TransitionOwner.State(node.FileId),
        };
        OnPropertyChanged(nameof(IsMakingTransition));
        SetProperty(ref _selectedNode, null, nameof(SelectedNode));
        UpdateInspector();
    }

    /// <summary>途中をやめて、始めた箱を選ぶ。途中でなければ、何もしない。</summary>
    public void CancelTransition()
    {
        if (_transitionOwner is not { } owner)
        {
            return;
        }
        EndTransition();
        if (StartNode(owner) is { } start)
        {
            Select(null, start, null);
        }
    }

    /// <summary>値を持つ選択の 1 つを消す。Entry、Any State、Exit の箱と、選択なしでは、何もしない。</summary>
    public void DeleteSelected()
    {
        if (_selectedParameter is { } parameter)
        {
            Edit("Delete Parameter", data => AnimatorControllerEdit.RemoveParameter(data, parameter.Name));
        }
        else if (_selectedNode is { Kind: AnimatorNodeKind.State, FileId: var state })
        {
            Edit("Delete State", data => AnimatorControllerEdit.RemoveState(data, state));
        }
        else if (_selectedEdge is { FileId: not 0 } edge)
        {
            Edit("Delete Transition", data => AnimatorControllerEdit.RemoveTransition(
                data, edge.Owner, AnimatorControllerEdit.TransitionIndex(data, edge.Owner, edge.FileId)));
        }
    }

    /// <summary>箱を離したときに 1 回呼ぶ。<paramref name="position"/> は箱の左上。</summary>
    public void MoveNode(AnimatorNodeViewModel node, GraphPosition position)
    {
        if (_document is null || !Nodes.Contains(node))
        {
            return;
        }
        if (PositionOf(_document.Data, node) == position)
        {
            // ドラッグで画面が書いた値を、文書の値に戻す。
            Sync();
            return;
        }
        if (node.Kind == AnimatorNodeKind.State)
        {
            Edit("Move State", data => AnimatorControllerEdit.SetState(data, node.FileId, state => state with { Position = position }));
            return;
        }
        var kind = node.Kind switch
        {
            AnimatorNodeKind.Entry => AnimatorFixedNode.Entry,
            AnimatorNodeKind.AnyState => AnimatorFixedNode.AnyState,
            _ => AnimatorFixedNode.Exit,
        };
        Edit("Move Node", data => AnimatorControllerEdit.SetFixedNodePosition(data, kind, position));
    }

    internal void RenameState(AnimatorNodeViewModel node, string text)
    {
        if (_document is null || text.Length == 0 || text == node.Name)
        {
            return;
        }
        var others = _document.Data.States.Where(state => state.FileId != node.FileId).Select(state => state.Name);
        var name = AnimatorControllerEdit.MakeUniqueName(text, others);
        if (name != node.Name)
        {
            Edit("Rename State", data => AnimatorControllerEdit.SetState(data, node.FileId, state => state with { Name = name }));
        }
    }

    internal void RenameParameter(AnimatorParameterRowViewModel row, string text)
    {
        if (_document is null || text.Length == 0 || text == row.Name)
        {
            return;
        }
        var oldName = row.Name;
        var others = _document.Data.Parameters.Select(parameter => parameter.Name).Where(other => other != oldName);
        var name = AnimatorControllerEdit.MakeUniqueName(text, others);
        if (name != oldName)
        {
            Edit("Rename Parameter", data => AnimatorControllerEdit.RenameParameter(data, oldName, name));
        }
    }

    /// <returns>断ったら偽。呼ぶ側が、欄を前の値に戻す。</returns>
    internal bool SetParameterNumber(AnimatorParameterRowViewModel row, double value)
    {
        if (IsHighlighting)
        {
            // 送っただけでは値は変わらない。欄を今の値に戻させる。
            SendParameterNumber(row, value);
            return false;
        }
        var name = row.Name;
        if (row.Type == AnimatorParameterType.Float)
        {
            var number = (float)value;
            if (!float.IsFinite(number))
            {
                Message = "初めの値が有限の数でない";
                return false;
            }
            return number == row.NumberValue
                || Edit("Set Parameter", data => AnimatorControllerEdit.SetParameter(data, name, parameter => parameter with { DefaultFloat = number }));
        }
        if (row.Type == AnimatorParameterType.Int)
        {
            // 小数は、0 の側へ切り捨てる。
            var whole = Math.Truncate(value);
            if (!double.IsFinite(whole) || whole < int.MinValue || whole > int.MaxValue)
            {
                Message = "初めの値が Int の範囲に入らない";
                return false;
            }
            var number = (int)whole;
            // 切り捨てた値が今と同じなら、積まずに、欄だけを今の値に戻させる。
            return number != row.NumberValue
                && Edit("Set Parameter", data => AnimatorControllerEdit.SetParameter(data, name, parameter => parameter with { DefaultInt = number }));
        }
        return true;
    }

    internal void SetParameterBool(AnimatorParameterRowViewModel row, bool value)
    {
        if (IsHighlighting)
        {
            SendParameterBool(row, value);
            return;
        }
        var name = row.Name;
        if (row.Type is AnimatorParameterType.Bool or AnimatorParameterType.Trigger && value != row.BoolValue)
        {
            Edit("Set Parameter", data => AnimatorControllerEdit.SetParameter(data, name, parameter => parameter with { DefaultBool = value }));
        }
    }

    private void OnAssetSelectionChanged(object? sender, EventArgs e)
    {
        if (_assetSelection?.Path is not null)
        {
            Select(_selectedParameter, null, null);
        }
        ShowSelected();
    }

    private void OnControllerClosed(AnimatorControllerDocument document)
    {
        if (ReferenceEquals(document, _document))
        {
            Show(null);
        }
    }

    private void OnDocumentChanged(object? sender, EventArgs e)
    {
        _isSyncing = true;
        Sync();
        _isSyncing = false;
        UpdateInspector();
        // 名前の変更と移動のあとに、新しいファイル名を出す。
        OnPropertyChanged(nameof(Title));
    }

    private void ShowSelected()
    {
        if (_assetSelection?.Path is not { } path || AssetTypeResolver.Resolve(path) != AssetTypeResolver.AnimatorController)
        {
            return;
        }
        var document = _documents!.OpenAnimatorController(_fullPath!(path));
        if (document is null)
        {
            Show(null);
            Message = $"開けない: {path}";
        }
        else if (!ReferenceEquals(document, _document))
        {
            Show(document);
        }
    }

    // 別のファイルに同じ番号があっても使い回さないように、箱と行を全部作り直す。
    private void Show(AnimatorControllerDocument? document)
    {
        if (_document is not null)
        {
            _document.Changed -= OnDocumentChanged;
        }
        EndTransition();
        BlendTree.Close();
        Select(null, null, null);
        Nodes.Clear();
        Parameters.Clear();
        _document = document;
        Message = string.Empty;
        if (document is not null)
        {
            document.Changed += OnDocumentChanged;
            Viewport.FrameAll(document.Data);
        }
        Sync();
        OnPropertyChanged(nameof(Document));
        OnPropertyChanged(nameof(Title));
        OnPropertyChanged(nameof(CanAddParameter));
    }

    /// <summary>どの編集も、ここを通す。断られたら <see cref="Message"/> に文を入れる。値と履歴は変わらない。</summary>
    private bool Edit(string name, Func<AnimatorControllerData, AnimatorControllerData> change)
    {
        if (_document is null)
        {
            return false;
        }
        try
        {
            _undo.Execute(AnimatorControllerCommands.Set(_document, name, change));
        }
        catch (AnimatorControllerEditException exception)
        {
            Message = exception.Message;
            return false;
        }
        Message = string.Empty;
        return true;
    }

    private void CompleteTransition(TransitionOwner owner, AnimatorNodeViewModel target)
    {
        if (target.Kind == AnimatorNodeKind.AnyState)
        {
            // 続けて、別の行き先を選べるようにする。
            Message = "Any State へは遷移できない";
            return;
        }
        var refusal = target.Kind switch
        {
            AnimatorNodeKind.Entry => "Entry へは遷移できない",
            AnimatorNodeKind.Exit when owner.IsEntry => "Entry の遷移は Exit へ行けない",
            AnimatorNodeKind.Exit when owner.IsAnyState => "Any State の遷移は Exit へ行けない",
            _ => null,
        };
        if (refusal is not null)
        {
            CancelTransition();
            Message = refusal;
            return;
        }
        EndTransition();
        var fileId = _document!.NewFileId();
        long? destination = target.Kind == AnimatorNodeKind.Exit ? null : target.FileId;
        Edit("Make Transition", data => AnimatorControllerEdit.AddTransition(data, owner, fileId, destination));
        if (StartNode(owner) is { } start)
        {
            Select(null, start, null);
        }
    }

    private void EndTransition()
    {
        if (_transitionOwner is not null)
        {
            _transitionOwner = null;
            OnPropertyChanged(nameof(IsMakingTransition));
        }
    }

    private AnimatorNodeViewModel? StartNode(TransitionOwner owner)
    {
        return owner.IsAnyState ? Nodes.FirstOrDefault(node => node.Kind == AnimatorNodeKind.AnyState)
            : owner.IsEntry ? Nodes.FirstOrDefault(node => node.Kind == AnimatorNodeKind.Entry)
            : Nodes.FirstOrDefault(node => node.Kind == AnimatorNodeKind.State && node.FileId == owner.FileId);
    }

    private void Select(AnimatorParameterRowViewModel? parameter, AnimatorNodeViewModel? node, AnimatorEdge? edge)
    {
        SetProperty(ref _selectedParameter, parameter, nameof(SelectedParameter));
        SetProperty(ref _selectedNode, node, nameof(SelectedNode));
        SetProperty(ref _selectedEdge, edge, nameof(SelectedEdge));
        BlendTree.Select(null);
        UpdateInspector();
    }

    private static GraphPosition PositionOf(AnimatorControllerData data, AnimatorNodeViewModel node)
    {
        return node.Kind switch
        {
            AnimatorNodeKind.Entry => data.EntryPosition,
            AnimatorNodeKind.AnyState => data.AnyStatePosition,
            AnimatorNodeKind.Exit => data.ExitPosition,
            _ => data.States.First(state => state.FileId == node.FileId).Position,
        };
    }
}

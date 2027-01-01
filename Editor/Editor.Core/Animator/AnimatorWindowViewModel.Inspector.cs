using SDEngine.Editor.Core.Assets;
using SDEngine.Editor.Core.Inspector.Animator;

namespace SDEngine.Editor.Core.Animator;

// 図の選択に合う Inspector を作って渡し、エンティティとアセットの選択に合わせて、図の選択を外す部分。
public sealed partial class AnimatorWindowViewModel
{
    private InspectorTarget? _inspected;
    private bool _isSyncing;

    private enum InspectorKind
    {
        State,
        TransitionList,
        Transition,
        BlendTree,
    }

    /// <summary>遷移を選ぶ。図に描かれない、行き先の状態が無い遷移も選べる。無い遷移なら、何もしない。</summary>
    public void SelectTransition(TransitionOwner owner, long fileId)
    {
        if (fileId != 0 && Edges.FirstOrDefault(edge => edge.Owner == owner && edge.FileId == fileId) is { } edge)
        {
            SelectedEdge = edge;
        }
    }

    /// <summary>
    /// 対象が前と同じなら、今の Inspector を使い続ける。編集のたびに作り直すと、入力中のフォーカスと、断った理由の文が消えるため。
    /// </summary>
    private void UpdateInspector()
    {
        // 箱と矢印の作り直しの途中の選択は、まだ古い。
        if (_isSyncing || _showInspector is null)
        {
            return;
        }
        var target = CurrentTarget();
        if (target == _inspected)
        {
            return;
        }
        _inspected = target;
        var inspector = target is null ? null : CreateInspector(target);
        _treeInspector = inspector as BlendTreeInspectorViewModel;
        _showInspector(inspector);
    }

    private InspectorTarget? CurrentTarget()
    {
        if (_document is null)
        {
            return null;
        }
        if (BlendTree.SelectedNode is { } node)
        {
            return new InspectorTarget(_document, InspectorKind.BlendTree, default, node.Tree);
        }
        if (_selectedEdge is { FileId: not 0 } edge)
        {
            return new InspectorTarget(_document, InspectorKind.Transition, edge.Owner, edge.FileId);
        }
        return _selectedNode?.Kind switch
        {
            AnimatorNodeKind.State =>
                new InspectorTarget(_document, InspectorKind.State, TransitionOwner.State(_selectedNode.FileId), _selectedNode.FileId),
            AnimatorNodeKind.AnyState => new InspectorTarget(_document, InspectorKind.TransitionList, TransitionOwner.AnyState, 0),
            AnimatorNodeKind.Entry => new InspectorTarget(_document, InspectorKind.TransitionList, TransitionOwner.Entry, 0),
            _ => null,
        };
    }

    private AnimatorGraphInspectorViewModel CreateInspector(InspectorTarget target)
    {
        return target.Kind switch
        {
            InspectorKind.State => new AnimatorStateInspectorViewModel(target.Document, _undo, target.FileId, _assets, SelectTransition, OpenBlendTree),
            InspectorKind.Transition => new AnimatorTransitionInspectorViewModel(target.Document, _undo, target.Owner, target.FileId),
            InspectorKind.BlendTree => new BlendTreeInspectorViewModel(
                target.Document, _undo, target.FileId, _assets, child => OnTreeChildSelected(target.FileId, child)),
            _ => new AnimatorTransitionListViewModel(target.Document, _undo, target.Owner, SelectTransition),
        };
    }

    // 選択が空になったときは、外さない。図で選んだときに、Inspector がほかの 2 つの選択を空にするため。
    private void OnSelectionChanged(object? sender, EventArgs e)
    {
        if (_selection is { Selected.Count: > 0 })
        {
            Select(_selectedParameter, null, null);
        }
        _openedGuid = null;
        ShowPrimary();
    }

    // 番号だけで比べると、別のファイルの同じ番号を、同じ対象とみなす。
    private sealed record InspectorTarget(AnimatorControllerDocument Document, InspectorKind Kind, TransitionOwner Owner, long FileId);
}

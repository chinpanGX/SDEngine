using System.Collections.ObjectModel;
using System.Globalization;
using SDEngine.Editor.Core.Assets;
using SDEngine.Editor.Core.Project;
using SDEngine.Editor.Core.Undo;

namespace SDEngine.Editor.Core.Inspector.Animator;

/// <summary>Blend Tree 1 つの Inspector。木は番号で覚える。</summary>
public sealed class BlendTreeInspectorViewModel : AnimatorGraphInspectorViewModel
{
    private const string EqualPositionsNotice = "Two or more of the positions are too close to each other.";

    // 並びは BlendTreeType の番号の順。
    private static readonly string[] s_types = ["1D", "2D Simple Directional", "2D Freeform Directional", "2D Freeform Cartesian"];

    private readonly long _tree;
    private readonly AssetReferenceCatalog? _assets;
    private readonly Action<int?>? _childSelected;
    private string _name = string.Empty;
    private IReadOnlyList<string> _types = [];
    private int _typeIndex;
    private bool _is1D;
    private IReadOnlyList<string> _parameters = [];
    private IReadOnlyList<string> _parameterValues = [];
    private int _parameterXIndex;
    private int _parameterYIndex;
    private BlendTreeChildRowViewModel? _selectedChild;
    private bool _automaticThresholds;
    private bool _canUseAutomaticThresholds;
    private bool _hasDiagram;
    private string _minText = string.Empty;
    private string _maxText = string.Empty;
    private IReadOnlyList<IReadOnlyList<GraphPosition>> _triangles = [];
    private IReadOnlyList<GraphPosition> _points = [];
    private string _notice = string.Empty;

    /// <param name="assets">Motion の名前を引く窓口。null のときは、名前の代わりに GUID を出す。</param>
    /// <param name="childSelected">表で選んだ子の番号を、図の選択に合わせる。選んだ行が無ければ null を渡す。</param>
    public BlendTreeInspectorViewModel(
        AnimatorControllerDocument document, UndoStack undo, long tree, AssetReferenceCatalog? assets, Action<int?>? childSelected = null)
        : base(document, undo)
    {
        _tree = tree;
        _assets = assets;
        _childSelected = childSelected;
        Reload();
    }

    /// <summary>空の文字は捨てる。ほかの木と重なってもよい。</summary>
    public string Name
    {
        get => _name;
        set
        {
            if (value.Length > 0 && value != _name)
            {
                EditTree("Rename Blend Tree", tree => tree with { Name = value });
            }
            OnPropertyChanged();
        }
    }

    /// <summary>今が Direct のときだけ、最後に Direct を出す。</summary>
    public IReadOnlyList<string> Types => _types;

    public int TypeIndex
    {
        get => _typeIndex;
        set
        {
            if (value < 0 || value >= _types.Count || value == _typeIndex)
            {
                return;
            }
            EditTree("Set Blend Type", tree => tree with { Type = (BlendTreeType)value });
            OnPropertyChanged();
        }
    }

    public bool Is1D
    {
        get => _is1D;
        private set => SetProperty(ref _is1D, value);
    }

    /// <summary>Float のパラメータ。今の値が使えないときだけ、後ろにそれを理由と一緒に出す。</summary>
    public IReadOnlyList<string> Parameters => _parameters;

    public int ParameterXIndex
    {
        get => _parameterXIndex;
        set => SetParameter(value, _parameterXIndex, nameof(ParameterXIndex), (tree, name) => tree with { ParameterX = name });
    }

    /// <summary>1D では使わない。1D で今の値が使えないときは -1。</summary>
    public int ParameterYIndex
    {
        get => _parameterYIndex;
        set => SetParameter(value, _parameterYIndex, nameof(ParameterYIndex), (tree, name) => tree with { ParameterY = name });
    }

    public ObservableCollection<BlendTreeChildRowViewModel> Children { get; } = [];

    public BlendTreeChildRowViewModel? SelectedChild
    {
        get => _selectedChild;
        set
        {
            // 読み直しで行が減ると、一覧が選択を外して書き戻す。図の選択は、窓が自分で直す。
            if (SetProperty(ref _selectedChild, value) && !IsRefreshing)
            {
                _childSelected?.Invoke(value?.Index);
            }
        }
    }

    public bool AutomaticThresholds
    {
        get => _automaticThresholds;
        set
        {
            if (value != _automaticThresholds)
            {
                Edit("Set Automate Thresholds", data => BlendTreeEdit.SetAutomaticThresholds(data, _tree, value));
            }
            OnPropertyChanged();
        }
    }

    public bool CanUseAutomaticThresholds
    {
        get => _canUseAutomaticThresholds;
        private set => SetProperty(ref _canUseAutomaticThresholds, value);
    }

    public bool HasDiagram
    {
        get => _hasDiagram;
        private set => SetProperty(ref _hasDiagram, value);
    }

    /// <summary>1D の図の左の端の値。</summary>
    public string MinText
    {
        get => _minText;
        private set => SetProperty(ref _minText, value);
    }

    /// <summary>1D の図の右の端の値。</summary>
    public string MaxText
    {
        get => _maxText;
        private set => SetProperty(ref _maxText, value);
    }

    /// <summary>1D の図の線。2D では空。</summary>
    public IReadOnlyList<IReadOnlyList<GraphPosition>> Triangles
    {
        get => _triangles;
        private set => SetProperty(ref _triangles, value);
    }

    /// <summary>2D の図の点。1D では空。</summary>
    public IReadOnlyList<GraphPosition> Points
    {
        get => _points;
        private set => SetProperty(ref _points, value);
    }

    /// <summary>2D で位置が同じ子があるときの文。無ければ空。</summary>
    public string Notice
    {
        get => _notice;
        private set => SetProperty(ref _notice, value);
    }

    protected override bool HasTarget => Document.Data.BlendTrees.Any(tree => tree.FileId == _tree);

    public void AddMotion()
    {
        Edit("Add Motion", data => BlendTreeEdit.AddChild(data, _tree, null));
    }

    public void AddBlendTree()
    {
        var newTree = Document.NewFileId();
        Edit("Add Blend Tree", data => BlendTreeEdit.AddBlendTree(data, _tree, newTree));
    }

    internal void SetThreshold(int index, float value)
    {
        int? moved = null;
        Edit("Set Threshold", data =>
        {
            (data, moved) = BlendTreeEdit.SetThreshold(data, _tree, index, value);
            return data;
        });
        if (moved is { } to && (to != index || SelectedChild?.Index == index))
        {
            SelectIndex(to);
        }
    }

    internal void MoveChild(int from, int to)
    {
        if (TryEdit("Move Motion", data => BlendTreeEdit.MoveChild(data, _tree, from, to)))
        {
            SelectIndex(to);
        }
    }

    internal void RemoveChild(int index)
    {
        // 読み直しで行が減ると、選んでいた行が消えることがあるので、先に覚える。
        var selected = SelectedChild?.Index;
        if (TryEdit("Remove Motion", data => BlendTreeEdit.RemoveChild(data, _tree, index)))
        {
            SelectIndex(selected == index ? null : selected > index ? selected - 1 : selected);
        }
    }

    internal void SetMotion(int index, AnimatorMotionReference? motion)
    {
        var selected = SelectedChild?.Index;
        if (TryEdit("Set Motion", data => BlendTreeEdit.SetChild(data, _tree, index, child => child with { Motion = motion })))
        {
            SelectIndex(selected);
        }
    }

    internal void SetChild(string name, int index, Func<BlendTreeChildData, BlendTreeChildData> change)
    {
        Edit(name, data => BlendTreeEdit.SetChild(data, _tree, index, change));
    }

    internal AssetPickerViewModel CreateMotionPicker(Action<AssetDragData?> assign)
    {
        return AssetPickerViewModel.ForAssets(AssetTypeResolver.AnimationClip, _assets, assign);
    }

    protected override void Refresh()
    {
        var data = Document.Data;
        var tree = BlendTreeEdit.Find(data, _tree);
        SetProperty(ref _name, tree.Name, nameof(Name));
        Is1D = tree.Type == BlendTreeType.Simple1D;
        ReadTypes(tree);
        ReadParameters(data, tree);
        ReadChildren(data, tree);
        SetProperty(ref _automaticThresholds, tree.AutomaticThresholds, nameof(AutomaticThresholds));
        CanUseAutomaticThresholds = Is1D && tree.Children.Count >= 2;
        ReadDiagram(tree);
    }

    private void ReadTypes(BlendTreeData tree)
    {
        if (Replace(ref _types, tree.Type == BlendTreeType.Direct ? [.. s_types, "Direct（使えない）"] : s_types))
        {
            _typeIndex = -1;
            OnPropertyChanged(nameof(Types));
        }
        _typeIndex = (int)tree.Type;
        // 選択肢を入れ替えると ComboBox の選択が外れるので、添字が同じでも読み直させる。
        OnPropertyChanged(nameof(TypeIndex));
    }

    private void ReadParameters(AnimatorControllerData data, BlendTreeData tree)
    {
        var floats = data.Parameters.Where(parameter => parameter.Type == AnimatorParameterType.Float).Select(parameter => parameter.Name).ToList();
        List<string> unusable = [.. (Is1D ? [tree.ParameterX] : new[] { tree.ParameterX, tree.ParameterY }).Distinct().Except(floats)];
        List<string> names =
        [
            .. floats,
            .. unusable.Select(name => name + (data.Parameters.Any(parameter => parameter.Name == name) ? "（Float でない）" : MissingMark)),
        ];
        _parameterValues = [.. floats, .. unusable];
        if (Replace(ref _parameters, names))
        {
            _parameterXIndex = -1;
            _parameterYIndex = -1;
            OnPropertyChanged(nameof(Parameters));
        }
        _parameterXIndex = _parameterValues.ToList().IndexOf(tree.ParameterX);
        _parameterYIndex = _parameterValues.ToList().IndexOf(tree.ParameterY);
        OnPropertyChanged(nameof(ParameterXIndex));
        OnPropertyChanged(nameof(ParameterYIndex));
    }

    // 行の実体は、番号で使い回す。作り直すと、入力中の欄のフォーカスが消えるため。
    private void ReadChildren(AnimatorControllerData data, BlendTreeData tree)
    {
        if (SelectedChild?.Index >= tree.Children.Count)
        {
            SelectedChild = null;
        }
        while (Children.Count > tree.Children.Count)
        {
            Children.RemoveAt(Children.Count - 1);
        }
        for (var i = 0; i < tree.Children.Count; i++)
        {
            var row = i < Children.Count ? Children[i] : new BlendTreeChildRowViewModel(this, i);
            row.Read(tree, MotionNameOf(data, _assets, tree.Children[i].Motion));
            if (i == Children.Count)
            {
                Children.Add(row);
            }
        }
    }

    private void ReadDiagram(BlendTreeData tree)
    {
        HasDiagram = tree.Children.Count >= 2 && tree.Type != BlendTreeType.Direct;
        var thresholds = tree.Children.Select(child => child.Threshold).ToList();
        var positions = tree.Children.Select(child => child.Position).ToList();
        Triangles = HasDiagram && Is1D ? BlendTreeDiagram.Triangles(thresholds) : [];
        Points = HasDiagram && !Is1D ? BlendTreeDiagram.Points(positions) : [];
        MinText = HasDiagram && Is1D ? thresholds.Min().ToString(CultureInfo.InvariantCulture) : string.Empty;
        MaxText = HasDiagram && Is1D ? thresholds.Max().ToString(CultureInfo.InvariantCulture) : string.Empty;
        Notice = HasDiagram && !Is1D && positions.Distinct().Count() < positions.Count ? EqualPositionsNotice : string.Empty;
    }

    private void SetParameter(int value, int current, string property, Func<BlendTreeData, string, BlendTreeData> change)
    {
        if (value < 0 || value >= _parameterValues.Count || value == current)
        {
            return;
        }
        var name = _parameterValues[value];
        EditTree("Set Blend Parameter", tree => change(tree, name));
        OnPropertyChanged(property);
    }

    private void EditTree(string name, Func<BlendTreeData, BlendTreeData> change)
    {
        Edit(name, data => BlendTreeEdit.SetTree(data, _tree, change));
    }

    private bool TryEdit(string name, Func<AnimatorControllerData, AnimatorControllerData> change)
    {
        var done = false;
        Edit(name, data =>
        {
            data = change(data);
            done = true;
            return data;
        });
        return done;
    }

    // 編集で図の箱が入れ替わっているので、選択が同じ番号でも知らせる。
    private void SelectIndex(int? index)
    {
        var row = index is { } at && at < Children.Count ? Children[at] : null;
        SetProperty(ref _selectedChild, row, nameof(SelectedChild));
        _childSelected?.Invoke(row?.Index);
    }
}

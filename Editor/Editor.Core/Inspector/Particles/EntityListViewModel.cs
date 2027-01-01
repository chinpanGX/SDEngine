using System.ComponentModel;
using System.Text.Json.Nodes;
using CommunityToolkit.Mvvm.Input;
using SDEngine.Editor.Core.Inspector.Fields;
using SDEngine.Editor.Core.Inspector.Rows;

namespace SDEngine.Editor.Core.Inspector.Particles;

/// <summary>
/// エンティティ参照の並び（Collision の Planes）。末尾に足す、末尾を消す、要素の割り当ては、どれも並びの全体を書き、Undo 1 回。
/// Prefab のインスタンスの中では編集を止める。並びは Prefab の上書きに書けず、変えても保存で消えるため。
/// </summary>
public sealed class EntityListViewModel : FieldRowViewModel, IDisposable
{
    private readonly Func<bool> _isLocked;
    private IReadOnlyList<EntityReferenceFieldViewModel> _elements = [];

    internal EntityListViewModel(FieldViewModel field, Func<bool> isLocked) : base(field)
    {
        _isLocked = isLocked;
        AddCommand = new RelayCommand(Add, () => CanEditElements);
        RemoveCommand = new RelayCommand(Remove, () => CanEditElements && Count > 0);
        ResizeElements();
        PropertyChanged += OnSelfPropertyChanged;
    }

    /// <summary>要素の欄（ラベルは「Element N」）。</summary>
    public IReadOnlyList<EntityReferenceFieldViewModel> Elements => _elements;

    /// <summary>末尾に None の要素を足す。</summary>
    public IRelayCommand AddCommand { get; }

    /// <summary>末尾の要素を消す。</summary>
    public IRelayCommand RemoveCommand { get; }

    /// <summary>Prefab のインスタンスの中なので編集できない。</summary>
    public bool IsLocked => _isLocked();

    public string LockedMessage => IsLocked ? $"Prefab のインスタンスでは、{Label} を変えられない。元の Prefab を開いて変える" : string.Empty;

    public bool CanEditElements => IsEnabled && !IsLocked;

    public void Dispose()
    {
        foreach (var element in _elements)
        {
            element.Dispose();
        }
    }

    internal JsonNode? GetElement(int index)
    {
        return index < Count ? Field.Value![index] : null;
    }

    internal void SetElement(int index, JsonNode? value)
    {
        if (CanEditElements && index < Count)
        {
            var next = Field.Value!.DeepClone().AsArray();
            next[index] = value;
            CommitValue(next);
        }
    }

    private int Count => (Field.Value as JsonArray)?.Count ?? 0;

    private void Add()
    {
        if (CanEditElements)
        {
            var next = Field.Value?.DeepClone().AsArray() ?? [];
            next.Add(null);
            CommitValue(next);
        }
    }

    private void Remove()
    {
        if (CanEditElements && Count > 0)
        {
            var next = Field.Value!.DeepClone().AsArray();
            next.RemoveAt(next.Count - 1);
            CommitValue(next);
        }
    }

    private void ResizeElements()
    {
        if (_elements.Count == Count)
        {
            return;
        }
        foreach (var removed in _elements.Skip(Count))
        {
            removed.Dispose();
            removed.Detach();
        }
        _elements =
        [
            .. _elements.Take(Count),
            .. Enumerable.Range(_elements.Count, Math.Max(Count - _elements.Count, 0))
                .Select(index => new EntityReferenceFieldViewModel(Field, this, index)),
        ];
        OnPropertyChanged(nameof(Elements));
    }

    private void OnSelfPropertyChanged(object? sender, PropertyChangedEventArgs e)
    {
        if (e.PropertyName == nameof(FieldViewModel.Value))
        {
            ResizeElements();
        }
        if (e.PropertyName is nameof(FieldViewModel.Value) or nameof(IsEnabled))
        {
            OnPropertyChanged(nameof(CanEditElements));
            AddCommand.NotifyCanExecuteChanged();
            RemoveCommand.NotifyCanExecuteChanged();
        }
    }
}

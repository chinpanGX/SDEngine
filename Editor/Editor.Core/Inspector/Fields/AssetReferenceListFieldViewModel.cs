using System.Text.Json.Nodes;
using CommunityToolkit.Mvvm.Input;
using SDEngine.Editor.Core.Inspector.Rows;

namespace SDEngine.Editor.Core.Inspector.Fields;

/// <summary>
/// アセット参照の並び（<c>ftype</c> が <c>list</c>、<c>element</c> が <c>{"kind":"asset"}</c> の <c>ref</c>。Mesh Renderer の Materials など。
/// FR-INS-07、D-EDT-27）。Unity の配列の見せ方: 折りたたみの見出し（ラベルは「Materials」）、要素の数（<see cref="Count"/>。
/// 数を入れると末尾で増減する）、要素ごとの <see cref="AssetReferenceFieldViewModel"/>（ラベルは「Element 0」「Element 1」…）、
/// 「+」（<see cref="AddCommand"/>。末尾に None を足す）と「−」（<see cref="RemoveCommand"/>。末尾を消す。0 個のときは無効）。
/// 並べ替えは作らない。要素数の変更と要素の割り当ては、それぞれ Undo 1 回（<c>SetFieldsCommand</c> で並び全体を置き換える）。
/// </summary>
public sealed class AssetReferenceListFieldViewModel : FieldRowViewModel
{
    private IReadOnlyList<AssetReferenceFieldViewModel> _elements = [];
    private bool _isExpanded = true;

    public AssetReferenceListFieldViewModel(FieldViewModel field) : base(field)
    {
        if (field.Schema.Element is not { Reference: not null })
        {
            throw new ArgumentException($"アセット参照の並びでないフィールド: {field.Name}", nameof(field));
        }
        AddCommand = new RelayCommand(() => Count++, () => IsEnabled);
        RemoveCommand = new RelayCommand(() => Count--, () => IsEnabled && Count > 0);
        RebuildElements();
        field.PropertyChanged += (_, e) =>
        {
            if (e.PropertyName == nameof(FieldViewModel.Value))
            {
                OnValueChanged();
            }
        };
    }

    /// <summary>折りたたみの状態（見出しの三角）。</summary>
    public bool IsExpanded
    {
        get => _isExpanded;
        set => SetProperty(ref _isExpanded, value);
    }

    /// <summary>要素の数。数を入れると、末尾に None を足すか、末尾から消す（Undo 1 回）。負の数は 0 にする。</summary>
    public int Count
    {
        get => Items().Count;
        set => Resize(value);
    }

    /// <summary>要素の欄（ラベルは「Element N」）。</summary>
    public IReadOnlyList<AssetReferenceFieldViewModel> Elements => _elements;

    /// <summary>「+」。末尾に None の要素を足す（Undo 1 回）。</summary>
    public IRelayCommand AddCommand { get; }

    /// <summary>「−」。末尾の要素を消す（Undo 1 回）。0 個のときは実行できない。</summary>
    public IRelayCommand RemoveCommand { get; }

    /// <summary>UI 自動化の ID（要素の数は <c>.Size</c>、「+」は <c>.Add</c>、「−」は <c>.Remove</c>、要素は <c>.Element0</c>）。</summary>
    public string SizeAutomationId => $"{AutomationId}.Size";

    internal JsonNode? GetElement(int index)
    {
        var items = Items();
        return index >= 0 && index < items.Count ? items[index] : null;
    }

    /// <summary>要素 1 つの割り当て。並び全体を置き換える 1 回の確定にする（今の値と同じなら何もしない）。</summary>
    internal void SetElement(int index, JsonNode? value)
    {
        var items = Items();
        if (index < 0 || index >= items.Count)
        {
            return;
        }
        var copy = Copy(items);
        copy[index] = value?.DeepClone();
        CommitValue(copy);
    }

    private void Resize(int count)
    {
        count = Math.Max(count, 0);
        var items = Items();
        if (count == items.Count)
        {
            return;
        }
        var copy = new JsonArray();
        for (var index = 0; index < count; ++index)
        {
            copy.Add(index < items.Count ? items[index]?.DeepClone() : null);
        }
        CommitValue(copy);
    }

    private JsonArray Items()
    {
        return Field.Value as JsonArray ?? [];
    }

    private static JsonArray Copy(JsonArray items)
    {
        var copy = new JsonArray();
        foreach (var item in items)
        {
            copy.Add(item?.DeepClone());
        }
        return copy;
    }

    private void RebuildElements()
    {
        // 捨てる要素は、フィールドの変更の購読を外す（外さないと、フィールドが古い要素を持ち続ける）。
        foreach (var old in _elements)
        {
            old.Detach();
        }
        _elements = [.. Enumerable.Range(0, Items().Count).Select(index => new AssetReferenceFieldViewModel(Field, this, index))];
    }

    private void OnValueChanged()
    {
        if (_elements.Count != Items().Count)
        {
            RebuildElements();
            OnPropertyChanged(nameof(Elements));
        }
        foreach (var element in _elements)
        {
            element.NotifyValueChanged();
        }
        OnPropertyChanged(nameof(Count));
        AddCommand.NotifyCanExecuteChanged();
        RemoveCommand.NotifyCanExecuteChanged();
    }
}

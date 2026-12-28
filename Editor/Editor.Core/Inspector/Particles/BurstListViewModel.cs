using System.Collections.ObjectModel;
using System.ComponentModel;
using System.Text.Json.Nodes;
using CommunityToolkit.Mvvm.ComponentModel;
using CommunityToolkit.Mvvm.Input;
using SDEngine.Editor.Core.Inspector.Fields;
using SDEngine.Editor.Core.Inspector.Rows;

namespace SDEngine.Editor.Core.Inspector.Particles;

/// <summary>
/// Bursts の並び。足す、消す、中の値の変更は、どれも並びの全体を書き、Undo 1 回。
/// Prefab のインスタンスの中では編集を止める。並びは Prefab の上書きに書けず、変えても保存で消えるため。
/// </summary>
public sealed class BurstListViewModel : FieldRowViewModel, IDisposable
{
    private readonly Func<bool> _isLocked;
    private readonly ObservableCollection<BurstRowViewModel> _bursts = [];

    internal BurstListViewModel(FieldViewModel field, Func<bool> isLocked) : base(field)
    {
        _isLocked = isLocked;
        Bursts = new ReadOnlyObservableCollection<BurstRowViewModel>(_bursts);
        AddCommand = new RelayCommand(Add, () => CanEditBursts);
        ResizeRows();
        PropertyChanged += OnSelfPropertyChanged;
    }

    /// <summary>行は番号で決まる。間の行を消すと、後ろの行の値が 1 つずつ前に移り、最後の行が無くなる。</summary>
    public ReadOnlyObservableCollection<BurstRowViewModel> Bursts { get; }

    public IRelayCommand AddCommand { get; }

    /// <summary>Prefab のインスタンスの中なので編集できない。</summary>
    public bool IsLocked => _isLocked();

    public string LockedMessage => IsLocked ? "Prefab のインスタンスでは、Bursts を変えられない。元の Prefab を開いて変える" : string.Empty;

    public bool CanEditBursts => IsEnabled && !IsLocked;

    public void Dispose()
    {
        foreach (var burst in _bursts)
        {
            burst.Dispose();
        }
    }

    internal void Remove(int index)
    {
        if (CanEditBursts && index < Count)
        {
            var next = Field.Value!.DeepClone().AsArray();
            next.RemoveAt(index);
            CommitValue(next);
        }
    }

    private int Count => (Field.Value as JsonArray)?.Count ?? 0;

    private void Add()
    {
        if (CanEditBursts)
        {
            var next = Field.Value!.DeepClone().AsArray();
            next.Add(Field.Schema.Element!.DefaultValue!.DeepClone());
            CommitValue(next);
        }
    }

    private void ResizeRows()
    {
        while (_bursts.Count > Count)
        {
            _bursts[^1].Dispose();
            _bursts.RemoveAt(_bursts.Count - 1);
        }
        while (_bursts.Count < Count)
        {
            _bursts.Add(new BurstRowViewModel(this, _bursts.Count));
        }
    }

    private void OnSelfPropertyChanged(object? sender, PropertyChangedEventArgs e)
    {
        if (e.PropertyName == nameof(FieldViewModel.Value))
        {
            ResizeRows();
        }
        if (e.PropertyName is nameof(FieldViewModel.Value) or nameof(IsEnabled))
        {
            OnPropertyChanged(nameof(CanEditBursts));
            AddCommand.NotifyCanExecuteChanged();
            foreach (var burst in _bursts)
            {
                burst.RemoveCommand.NotifyCanExecuteChanged();
            }
        }
    }
}

/// <summary>Burst 1 つ。</summary>
public sealed class BurstRowViewModel : ObservableObject, IDisposable
{
    private readonly StructFieldInspector _struct;

    internal BurstRowViewModel(BurstListViewModel owner, int index)
    {
        _struct = new StructFieldInspector(owner.Field, index, () => owner.CanEditBursts);
        AutomationId = $"{owner.AutomationId}.{index}";
        Time = Row<FloatFieldViewModel>("time");
        Count = Row<MinMaxCurveRowViewModel>("count");
        Cycles = Row<IntFieldViewModel>("cycles");
        Interval = Row<FloatFieldViewModel>("interval");
        Probability = Row<FloatFieldViewModel>("probability");
        RemoveCommand = new RelayCommand(() => owner.Remove(index), () => owner.CanEditBursts);
        Cycles.PropertyChanged += OnCyclesChanged;
    }

    public string AutomationId { get; }

    public FloatFieldViewModel Time { get; }

    public MinMaxCurveRowViewModel Count { get; }

    public IntFieldViewModel Cycles { get; }

    public FloatFieldViewModel Interval { get; }

    public FloatFieldViewModel Probability { get; }

    public IRelayCommand RemoveCommand { get; }

    /// <summary>粒を出し続ける。ファイルでは、回数 0 で表す。オフにすると 1 に戻す。</summary>
    public bool IsInfinite
    {
        get => Cycles.Value == 0;
        set
        {
            if (value != IsInfinite)
            {
                Cycles.Commit(value ? 0 : 1);
            }
        }
    }

    public bool IsCyclesEnabled => Cycles.IsEnabled && !IsInfinite;

    public void Dispose()
    {
        Count.Dispose();
        _struct.Dispose();
    }

    private T Row<T>(string name) where T : FieldRowViewModel
    {
        return (T)StructFieldInspector.CreateRow(_struct.Inspector.Field(name));
    }

    private void OnCyclesChanged(object? sender, PropertyChangedEventArgs e)
    {
        OnPropertyChanged(nameof(IsInfinite));
        OnPropertyChanged(nameof(IsCyclesEnabled));
    }
}

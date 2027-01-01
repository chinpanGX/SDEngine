using System.Collections.ObjectModel;
using System.ComponentModel;
using System.Text.Json.Nodes;
using CommunityToolkit.Mvvm.Input;
using SDEngine.Editor.Core.Inspector.Fields;
using SDEngine.Editor.Core.Inspector.Rows;

namespace SDEngine.Editor.Core.Inspector.Particles;

/// <summary>
/// Sub Emitters の並び。足す、消す、中の値の変更は、どれも並びの全体を書き、Undo 1 回。
/// Prefab のインスタンスの中では編集を止める。並びは Prefab の上書きに書けず、変えても保存で消えるため。
/// </summary>
public sealed class SubEmitterListViewModel : FieldRowViewModel, IDisposable
{
    private readonly Func<bool> _isLocked;
    private readonly ObservableCollection<SubEmitterRowViewModel> _subEmitters = [];

    internal SubEmitterListViewModel(FieldViewModel field, Func<bool> isLocked) : base(field)
    {
        _isLocked = isLocked;
        SubEmitters = new ReadOnlyObservableCollection<SubEmitterRowViewModel>(_subEmitters);
        AddCommand = new RelayCommand(Add, () => CanEditSubEmitters);
        ResizeRows();
        PropertyChanged += OnSelfPropertyChanged;
    }

    /// <summary>行は番号で決まる。間の行を消すと、後ろの行の値が 1 つずつ前に移り、最後の行が無くなる。</summary>
    public ReadOnlyObservableCollection<SubEmitterRowViewModel> SubEmitters { get; }

    public IRelayCommand AddCommand { get; }

    /// <summary>Prefab のインスタンスの中なので編集できない。</summary>
    public bool IsLocked => _isLocked();

    public string LockedMessage => IsLocked ? "Prefab のインスタンスでは、Sub Emitters を変えられない。元の Prefab を開いて変える" : string.Empty;

    public bool CanEditSubEmitters => IsEnabled && !IsLocked;

    public void Dispose()
    {
        foreach (var row in _subEmitters)
        {
            row.Dispose();
        }
    }

    internal void Remove(int index)
    {
        if (CanEditSubEmitters && index < Count)
        {
            var next = Field.Value!.DeepClone().AsArray();
            next.RemoveAt(index);
            CommitValue(next);
        }
    }

    private int Count => (Field.Value as JsonArray)?.Count ?? 0;

    private void Add()
    {
        if (CanEditSubEmitters)
        {
            var next = Field.Value!.DeepClone().AsArray();
            next.Add(Field.Schema.Element!.DefaultValue!.DeepClone());
            CommitValue(next);
        }
    }

    private void ResizeRows()
    {
        while (_subEmitters.Count > Count)
        {
            _subEmitters[^1].Dispose();
            _subEmitters.RemoveAt(_subEmitters.Count - 1);
        }
        while (_subEmitters.Count < Count)
        {
            _subEmitters.Add(new SubEmitterRowViewModel(this, _subEmitters.Count));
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
            OnPropertyChanged(nameof(CanEditSubEmitters));
            AddCommand.NotifyCanExecuteChanged();
            foreach (var row in _subEmitters)
            {
                row.RemoveCommand.NotifyCanExecuteChanged();
            }
        }
    }
}

/// <summary>Sub Emitters の 1 行。</summary>
public sealed class SubEmitterRowViewModel : IDisposable
{
    private readonly StructFieldInspector _struct;

    internal SubEmitterRowViewModel(SubEmitterListViewModel owner, int index)
    {
        _struct = new StructFieldInspector(owner.Field, index, () => owner.CanEditSubEmitters);
        AutomationId = $"{owner.AutomationId}.{index}";
        System = new EntityReferenceFieldViewModel(_struct.Inspector.Field("system"));
        Type = Row<EnumFieldViewModel>("type");
        InheritColor = Row<BoolFieldViewModel>("inheritColor");
        InheritSize = Row<BoolFieldViewModel>("inheritSize");
        InheritRotation = Row<BoolFieldViewModel>("inheritRotation");
        InheritLifetime = Row<BoolFieldViewModel>("inheritLifetime");
        EmitProbability = Row<FloatFieldViewModel>("emitProbability");
        Fields = [System, Type, InheritColor, InheritSize, InheritRotation, InheritLifetime, EmitProbability];
        RemoveCommand = new RelayCommand(() => owner.Remove(index), () => owner.CanEditSubEmitters);
    }

    public string AutomationId { get; }

    /// <summary>粒を出す Particle System。</summary>
    public EntityReferenceFieldViewModel System { get; }

    public EnumFieldViewModel Type { get; }

    public BoolFieldViewModel InheritColor { get; }

    public BoolFieldViewModel InheritSize { get; }

    public BoolFieldViewModel InheritRotation { get; }

    public BoolFieldViewModel InheritLifetime { get; }

    public FloatFieldViewModel EmitProbability { get; }

    /// <summary>画面に出す順の、全部の欄。</summary>
    public IReadOnlyList<FieldRowViewModel> Fields { get; }

    public IRelayCommand RemoveCommand { get; }

    public void Dispose()
    {
        System.Dispose();
        _struct.Dispose();
    }

    private T Row<T>(string name) where T : FieldRowViewModel
    {
        return (T)StructFieldInspector.CreateRow(_struct.Inspector.Field(name));
    }
}

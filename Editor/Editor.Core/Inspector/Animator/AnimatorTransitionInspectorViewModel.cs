using System.Collections.ObjectModel;
using SDEngine.Editor.Core.Assets;
using SDEngine.Editor.Core.Undo;

namespace SDEngine.Editor.Core.Inspector.Animator;

/// <summary>遷移 1 つの Inspector。遷移は持ち主と番号で覚える。並べ替えのあとに、別の遷移を変えないため。</summary>
public sealed class AnimatorTransitionInspectorViewModel : AnimatorGraphInspectorViewModel
{
    private const string UnusedWarning = "条件も Exit Time も無いので、この遷移は使われない";

    private readonly TransitionOwner _owner;
    private readonly long _transition;
    private string _title = string.Empty;
    private IReadOnlyList<string> _destinations = [];
    private IReadOnlyList<long?> _destinationStates = [];
    private int _destinationIndex;
    private long? _destination;
    private bool _hasExitTime;
    private float _exitTime;
    private bool _hasFixedDuration;
    private float _duration;
    private float _offset;
    private int _interruptionSourceIndex;
    private bool _orderedInterruption;
    private bool _canTransitionToSelf;
    private string _warning = string.Empty;
    private bool _canAddCondition;

    public AnimatorTransitionInspectorViewModel(AnimatorControllerDocument document, UndoStack undo, TransitionOwner owner, long transition)
        : base(document, undo)
    {
        _owner = owner;
        _transition = transition;
        Reload();
    }

    /// <summary>「Idle → Walk」の形。</summary>
    public string Title
    {
        get => _title;
        private set => SetProperty(ref _title, value);
    }

    /// <summary>状態の名前。状態の遷移は、そのあとに Exit。今の行き先の状態が無いときだけ、最後にその印を出す。</summary>
    public IReadOnlyList<string> Destinations => _destinations;

    public int DestinationIndex
    {
        get => _destinationIndex;
        set
        {
            if (value < 0 || value >= _destinationStates.Count || value == _destinationIndex)
            {
                return;
            }
            var destination = _destinationStates[value];
            // 同じ状態が 2 回あるファイルでは、添字が違っても行き先は同じ。
            if (destination != _destination)
            {
                Edit("Set Destination", data => AnimatorControllerEdit.SetDestination(data, _owner, IndexIn(data), destination));
            }
            OnPropertyChanged();
        }
    }

    public bool IsEntry => _owner.IsEntry;

    public bool IsAnyState => _owner.IsAnyState;

    public bool HasExitTime
    {
        get => _hasExitTime;
        set
        {
            if (value != _hasExitTime)
            {
                EditTransition("Set Has Exit Time", transition => transition with { HasExitTime = value });
            }
        }
    }

    /// <summary>負の値は 0 にする。<see cref="Duration"/> と <see cref="Offset"/> も同じ。</summary>
    public float ExitTime
    {
        get => _exitTime;
        set => SetTime(nameof(ExitTime), _exitTime, value, (transition, time) => transition with { ExitTime = time });
    }

    public bool HasFixedDuration
    {
        get => _hasFixedDuration;
        set
        {
            if (value != _hasFixedDuration)
            {
                EditTransition("Set Fixed Duration", transition => transition with { HasFixedDuration = value });
            }
        }
    }

    public float Duration
    {
        get => _duration;
        set => SetTime(nameof(Duration), _duration, value, (transition, time) => transition with { Duration = time });
    }

    public float Offset
    {
        get => _offset;
        set => SetTime(nameof(Offset), _offset, value, (transition, time) => transition with { Offset = time });
    }

    /// <summary>並びは <see cref="TransitionInterruptionSource"/> の番号の順。</summary>
    public IReadOnlyList<string> InterruptionSources { get; } =
        ["None", "Current State", "Next State", "Current State Then Next State", "Next State Then Current State"];

    public int InterruptionSourceIndex
    {
        get => _interruptionSourceIndex;
        set
        {
            if (value >= 0 && value < InterruptionSources.Count && value != _interruptionSourceIndex)
            {
                EditTransition(
                    "Set Interruption Source", transition => transition with { InterruptionSource = (TransitionInterruptionSource)value });
            }
        }
    }

    public bool OrderedInterruption
    {
        get => _orderedInterruption;
        set
        {
            if (value != _orderedInterruption)
            {
                EditTransition("Set Ordered Interruption", transition => transition with { OrderedInterruption = value });
            }
        }
    }

    public bool CanTransitionToSelf
    {
        get => _canTransitionToSelf;
        set
        {
            if (value != _canTransitionToSelf)
            {
                EditTransition("Set Can Transition To Self", transition => transition with { CanTransitionToSelf = value });
            }
        }
    }

    /// <summary>無ければ空。</summary>
    public string Warning
    {
        get => _warning;
        private set => SetProperty(ref _warning, value);
    }

    public ObservableCollection<AnimatorConditionRowViewModel> Conditions { get; } = [];

    /// <summary>パラメータが 1 つも無ければ偽。</summary>
    public bool CanAddCondition
    {
        get => _canAddCondition;
        private set => SetProperty(ref _canAddCondition, value);
    }

    protected override bool HasTarget => IndexIn(Document.Data) >= 0;

    public void AddCondition()
    {
        if (Document.Data.Parameters is not [var parameter, ..])
        {
            return;
        }
        var condition = new AnimatorConditionData(parameter.Name, AnimatorControllerEdit.AllowedModes(parameter.Type)[0], 0);
        Edit("Add Condition", data => AnimatorControllerEdit.AddCondition(data, _owner, IndexIn(data), condition));
    }

    internal void EditCondition(string name, Func<AnimatorControllerData, TransitionOwner, int, AnimatorControllerData> change)
    {
        Edit(name, data => change(data, _owner, IndexIn(data)));
    }

    protected override void Refresh()
    {
        var data = Document.Data;
        var index = IndexIn(data);
        var (_, destination, conditions) = AnimatorControllerEdit.TransitionsOf(data, _owner)[index];
        Title = AnimatorTransitionListViewModel.TitleOf(data, _owner, destination);
        ReadDestinations(data, destination);
        if (!_owner.IsEntry)
        {
            var transition = AnimatorControllerEdit.Transitions(data, _owner)[index];
            SetProperty(ref _hasExitTime, transition.HasExitTime, nameof(HasExitTime));
            SetProperty(ref _exitTime, transition.ExitTime, nameof(ExitTime));
            SetProperty(ref _hasFixedDuration, transition.HasFixedDuration, nameof(HasFixedDuration));
            SetProperty(ref _duration, transition.Duration, nameof(Duration));
            SetProperty(ref _offset, transition.Offset, nameof(Offset));
            SetProperty(ref _interruptionSourceIndex, (int)transition.InterruptionSource, nameof(InterruptionSourceIndex));
            SetProperty(ref _orderedInterruption, transition.OrderedInterruption, nameof(OrderedInterruption));
            SetProperty(ref _canTransitionToSelf, transition.CanTransitionToSelf, nameof(CanTransitionToSelf));
            Warning = conditions.Count == 0 && !transition.HasExitTime ? UnusedWarning : string.Empty;
        }
        ReadConditions(data, conditions);
        CanAddCondition = data.Parameters.Count > 0;
    }

    private void ReadDestinations(AnimatorControllerData data, long? destination)
    {
        List<long?> states = [.. data.States.Select(state => (long?)state.FileId)];
        List<string> names = [.. data.States.Select(state => state.Name)];
        // Any State からは Exit を選べない。ファイルの行き先がもう Exit のときだけ出す。
        if (!_owner.IsEntry && (!_owner.IsAnyState || destination is null))
        {
            states.Add(null);
            names.Add("Exit");
        }
        if (!states.Contains(destination))
        {
            states.Add(destination);
            names.Add(MissingMark);
        }
        _destinationStates = states;
        _destination = destination;
        if (Replace(ref _destinations, names))
        {
            _destinationIndex = -1;
            OnPropertyChanged(nameof(Destinations));
        }
        _destinationIndex = states.IndexOf(destination);
        // 選択肢を入れ替えると ComboBox の選択が外れるので、添字が同じでも読み直させる。
        OnPropertyChanged(nameof(DestinationIndex));
    }

    // 行は並びの位置ごとに使い続ける。作り直すと、入力中の欄のフォーカスが外れるため。
    private void ReadConditions(AnimatorControllerData data, IReadOnlyList<AnimatorConditionData> conditions)
    {
        while (Conditions.Count > conditions.Count)
        {
            Conditions.RemoveAt(Conditions.Count - 1);
        }
        for (var i = 0; i < conditions.Count; i++)
        {
            var row = i < Conditions.Count ? Conditions[i] : new AnimatorConditionRowViewModel(this, i);
            row.Read(data, conditions[i], conditions.Count);
            if (i == Conditions.Count)
            {
                Conditions.Add(row);
            }
        }
    }

    private int IndexIn(AnimatorControllerData data)
    {
        return AnimatorControllerEdit.TransitionIndex(data, _owner, _transition);
    }

    private void SetTime(string property, float current, float value, Func<AnimatorTransitionData, float, AnimatorTransitionData> change)
    {
        // NaN は NaN のまま渡り、断られる。
        var time = MathF.Max(0, value);
        if (!time.Equals(current))
        {
            EditTransition($"Set {property}", transition => change(transition, time));
        }
        // 断られた値と、0 に直した値の元の文字を、欄から消す。
        OnPropertyChanged(property);
    }

    private void EditTransition(string name, Func<AnimatorTransitionData, AnimatorTransitionData> change)
    {
        Edit(name, data => AnimatorControllerEdit.SetTransition(data, _owner, IndexIn(data), change));
    }
}

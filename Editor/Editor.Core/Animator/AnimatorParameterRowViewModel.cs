using System.Text.Json;
using System.Text.Json.Nodes;
using CommunityToolkit.Mvvm.ComponentModel;
using SDEngine.Editor.Core.Assets;

namespace SDEngine.Editor.Core.Animator;

/// <summary>Animator のパラメータの行 1 つ。</summary>
public sealed class AnimatorParameterRowViewModel : ObservableObject
{
    private readonly AnimatorWindowViewModel _owner;
    private string _name = string.Empty;
    private AnimatorParameterType _type;
    private double _number;
    private bool _bool;
    private bool _isRenaming;
    private bool _isEditing;
    private bool _isValueEnabled = true;
    private AnimatorParameterData? _data;
    // 入力中に受けて、まだ欄に出していない値がある。
    private bool _hasPendingValue;
    private double _pendingNumber;

    internal AnimatorParameterRowViewModel(AnimatorWindowViewModel owner)
    {
        _owner = owner;
    }

    public string Name
    {
        get => _name;
        private set
        {
            if (SetProperty(ref _name, value))
            {
                OnPropertyChanged(nameof(AutomationId));
            }
        }
    }

    /// <summary>UI Automation で行を探すための名前。</summary>
    public string AutomationId => $"Animator.Parameter.{Name}";

    public AnimatorParameterType Type
    {
        get => _type;
        private set
        {
            if (SetProperty(ref _type, value))
            {
                OnPropertyChanged(nameof(IsNumber));
                OnPropertyChanged(nameof(IsInteger));
                OnPropertyChanged(nameof(IsBool));
            }
        }
    }

    /// <summary>初めの値が数の欄（Float と Int）。偽なら、チェックボックス（Bool と Trigger）。</summary>
    public bool IsNumber => Type is AnimatorParameterType.Float or AnimatorParameterType.Int;

    public bool IsInteger => Type == AnimatorParameterType.Int;

    /// <summary>初めの値がチェックボックス（Bool と Trigger）。</summary>
    public bool IsBool => !IsNumber;

    public bool IsRenaming
    {
        get => _isRenaming;
        set => SetProperty(ref _isRenaming, value);
    }

    /// <summary>数の欄にフォーカスがある。画面が書く。真のあいだ、再生中に受けた値で欄を書き換えない。</summary>
    public bool IsEditing
    {
        get => _isEditing;
        set
        {
            if (SetProperty(ref _isEditing, value) && !value && _hasPendingValue)
            {
                _hasPendingValue = false;
                SetProperty(ref _number, _pendingNumber, nameof(NumberValue));
            }
        }
    }

    /// <summary>再生中に、受けた値に無い行（名前か種類が合わない行）だけ偽。偽の行は、初めの値を出し、書いても何もしない。</summary>
    public bool IsValueEnabled
    {
        get => _isValueEnabled;
        private set => SetProperty(ref _isValueEnabled, value);
    }

    /// <summary>
    /// Float と Int の値。ほかの種類では 0 で、書いても何もしない。Int は、0 の側へ切り捨てる。
    /// 停止中は初めの値で、書くと文書を変える。再生中の Controller では今の値で、書くとランタイムへ送り、文書は変えない。
    /// 再生中に、有限でない Float を受けたときは NaN。
    /// 断ったとき、切り捨てた値が今と同じとき、再生中に送ったときは、欄を今の値に戻すために、変更を知らせる。
    /// </summary>
    public double NumberValue
    {
        get => _number;
        set
        {
            if (!_owner.SetParameterNumber(this, value))
            {
                OnPropertyChanged();
            }
        }
    }

    /// <summary>
    /// Bool と Trigger の値。ほかの種類では偽で、書いても何もしない。停止中は初めの値、再生中の Controller では今の値。
    /// </summary>
    public bool BoolValue
    {
        get => _bool;
        set
        {
            _owner.SetParameterBool(this, value);
            if (_bool != value)
            {
                // 再生中は、送っただけでは値が変わらない。チェックを今の値に戻させる。
                OnPropertyChanged();
            }
        }
    }

    /// <summary>名前の入力を終えて、名前を変える。空なら前の名前のまま。同じ名前がほかにあれば、番号を付ける。</summary>
    public void CommitName(string text)
    {
        IsRenaming = false;
        _owner.RenameParameter(this, text);
    }

    /// <summary>名前と種類を読む。値は、このあとの <see cref="ReadLive"/> で出す。</summary>
    internal void Read(AnimatorParameterData parameter)
    {
        Name = parameter.Name;
        Type = parameter.Type;
        _data = parameter;
    }

    /// <param name="isLive">再生中の値を出す。偽なら、初めの値を出す。</param>
    /// <param name="hasValue">受けた値に、同じ名前のものがある。</param>
    /// <param name="force">入力の途中でも、欄を書き換える。</param>
    internal void ReadLive(bool isLive, bool hasValue, JsonNode? value, bool force)
    {
        if (_data is not { } data)
        {
            return;
        }
        double number = data.Type switch
        {
            AnimatorParameterType.Float => data.DefaultFloat,
            AnimatorParameterType.Int => data.DefaultInt,
            _ => 0,
        };
        var flag = data.Type is AnimatorParameterType.Bool or AnimatorParameterType.Trigger && data.DefaultBool;
        var isEnabled = true;
        if (isLive)
        {
            var kind = value?.GetValueKind() ?? JsonValueKind.Null;
            if (hasValue && IsNumber && kind == JsonValueKind.Number)
            {
                // GetValue は、int から作った値を double で読めない。
                number = value.Deserialize<double>();
            }
            else if (hasValue && data.Type == AnimatorParameterType.Float && kind == JsonValueKind.Null)
            {
                // ランタイムは、有限でない Float を null で送る。
                number = double.NaN;
            }
            else if (hasValue && IsBool && kind is JsonValueKind.True or JsonValueKind.False)
            {
                flag = kind == JsonValueKind.True;
            }
            else
            {
                isEnabled = false;
            }
        }
        IsValueEnabled = isEnabled;
        SetProperty(ref _bool, flag, nameof(BoolValue));
        if (isLive && _isEditing && !force)
        {
            _hasPendingValue = true;
            _pendingNumber = number;
            return;
        }
        _hasPendingValue = false;
        if (!SetProperty(ref _number, number, nameof(NumberValue)) && force)
        {
            // 値が同じでも、入力の途中の文字を捨てさせる。
            OnPropertyChanged(nameof(NumberValue));
        }
    }
}

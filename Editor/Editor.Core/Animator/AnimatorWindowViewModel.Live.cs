using System.ComponentModel;
using System.Text.Json.Nodes;
using SDEngine.Editor.Core.Assets;
using SDEngine.Editor.Core.Data;
using SDEngine.Editor.Core.Inspector;

namespace SDEngine.Editor.Core.Animator;

/// <summary>途中の遷移。FileId は矢印の番号、Weight は 0〜1。</summary>
public sealed record AnimatorActiveTransition(long FileId, double Weight);

// 再生中の値を、箱、矢印、行に出す部分。
public sealed partial class AnimatorWindowViewModel
{
    private readonly SceneDocument? _scene;
    private readonly Func<string, string?>? _pathOfGuid;
    private readonly AnimatorLiveState? _live;
    private readonly PlayEntityStore? _playEntity;
    // 今の選択で、最後に開こうとした Controller。値は再生中に何度も届くので、同じものを開き直さないために持つ。
    private string? _openedGuid;
    private AnimatorActiveTransition? _activeTransition;
    private bool _wasHighlighting;

    /// <summary>パネルが見えている。画面が書く。偽のあいだは、ランタイムに値を送らせない。</summary>
    public bool IsVisible
    {
        get => _live?.IsVisible ?? false;
        set
        {
            if (_live is not null)
            {
                _live.IsVisible = value;
            }
        }
    }

    /// <summary>無いときと、スクリプトが始めた遷移（CrossFade）の途中は null。</summary>
    public AnimatorActiveTransition? ActiveTransition
    {
        get => _activeTransition;
        private set => SetProperty(ref _activeTransition, value);
    }

    /// <summary>表示中の文書があり、停止中のときだけ真。パネルの Controller が動いているかは見ない。</summary>
    public bool CanAddParameter => _document is not null && _live is not { IsPlaying: true };

    // 受けた値が、表示中の文書の Controller のもの。番号だけで比べると、別のファイルの同じ番号を強調する。
    private bool IsHighlighting =>
        _live?.Current is { } current
        && _document is { Path: not null } shown
        && _pathOfGuid?.Invoke(current.Controller) is { } path
        // パスの文字は比べない。_fullPath の結果は区切りの文字が混ざり、文書のパスと同じ文字にならない。
        && ReferenceEquals(_documents!.FindAnimatorController(_fullPath!(path)), shown);

    private void OnLiveChanged(object? sender, PropertyChangedEventArgs e)
    {
        if (e.PropertyName == nameof(AnimatorLiveState.IsPlaying))
        {
            OnPropertyChanged(nameof(CanAddParameter));
        }
        else if (e.PropertyName == nameof(AnimatorLiveState.Current))
        {
            ApplyLive();
        }
    }

    // 選んだエンティティに Animator があれば、値を受ける対象にし、その Controller を出す。
    // Animator の無いエンティティと、選択を外したときは、前のまま。
    // 再生中だけあるエンティティの Controller は、値が届くまで空なので、届いたときにも呼ぶ。
    private void ShowPrimary()
    {
        if (_live is null || _selection?.Primary is not { } id
            || (_scene?.Find(id)?.FindComponent("Animator") ?? _playEntity?.Document.Find(id)?.FindComponent("Animator")) is not { } animator)
        {
            return;
        }
        _live.Target = id;
        if (animator.Get("controller") is not JsonObject reference
            || reference["guid"] is not JsonValue guidNode
            || !guidNode.TryGetValue<string>(out var guid)
            || guid == _openedGuid
            || _pathOfGuid?.Invoke(guid) is not { } path)
        {
            return;
        }
        _openedGuid = guid;
        var document = _documents!.OpenAnimatorController(_fullPath!(path));
        if (document is not null && !ReferenceEquals(document, _document))
        {
            Show(document);
        }
    }

    // 受けた値か文書が変わるたびに呼ぶ。強調が無ければ、箱と行を、文書の値だけの表示に戻す。
    private void ApplyLive()
    {
        var current = IsHighlighting ? _live!.Current : null;
        // 強調が始まるか終わったときは、入力の途中の欄も読み直させる。停止のあとに、再生中の入力を文書へ書かないため。
        var force = (current is not null) != _wasHighlighting;
        _wasHighlighting = current is not null;

        var states = _document?.Data.States;
        foreach (var node in Nodes)
        {
            var isState = node.Kind == AnimatorNodeKind.State && current is not null;
            var isActive = isState && node.FileId == current!.CurrentState;
            var isNext = isState && node.FileId == current!.NextState;
            double? progress = null;
            if (isActive || isNext)
            {
                // 同じ状態への遷移では、今の状態の進みを出す。
                double raw = isActive ? current!.CurrentProgress : current!.NextProgress;
                var loops = states?.FirstOrDefault(state => state.FileId == node.FileId)?.Loop ?? true;
                progress = loops ? raw - Math.Floor(raw) : Math.Clamp(raw, 0, 1);
            }
            node.ReadLive(isActive, isNext, progress);
        }
        ActiveTransition = current is { Transition: not 0 }
            ? new AnimatorActiveTransition(current.Transition, Math.Clamp(current.Weight, 0, 1))
            : null;
        foreach (var row in Parameters)
        {
            // 同じ名前が 2 つあれば、上のもの。
            var entry = current?.Parameters.FirstOrDefault(parameter => parameter.Name == row.Name);
            row.ReadLive(current is not null, entry is not null, entry?.Value, force);
        }
    }

    // 再生中の値は、文書と Undo に触らずに送る。表示は、次に受けた値で変える。
    private void SendParameterNumber(AnimatorParameterRowViewModel row, double value)
    {
        if (!row.IsValueEnabled)
        {
            return;
        }
        if (row.Type == AnimatorParameterType.Float)
        {
            var number = (float)value;
            if (!float.IsFinite(number))
            {
                Message = "値が有限の数でない";
                return;
            }
            _live!.SetParameter(row.Name, JsonValue.Create(number));
            Message = string.Empty;
        }
        else if (row.Type == AnimatorParameterType.Int)
        {
            // 小数は、0 の側へ切り捨てる。小数の形のまま送ると、ランタイムが捨てる。
            var whole = Math.Truncate(value);
            if (!double.IsFinite(whole) || whole < int.MinValue || whole > int.MaxValue)
            {
                Message = "値が Int の範囲に入らない";
                return;
            }
            _live!.SetParameter(row.Name, JsonValue.Create((int)whole));
            Message = string.Empty;
        }
    }

    private void SendParameterBool(AnimatorParameterRowViewModel row, bool value)
    {
        if (row.IsValueEnabled && row.Type is AnimatorParameterType.Bool or AnimatorParameterType.Trigger)
        {
            _live!.SetParameter(row.Name, JsonValue.Create(value));
            Message = string.Empty;
        }
    }
}

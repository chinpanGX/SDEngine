using System.Text.Json.Nodes;
using CommunityToolkit.Mvvm.ComponentModel;
using SDEngine.Editor.Core.Data;
using SDEngine.Editor.Core.Undo;

namespace SDEngine.Editor.Core.Inspector;

/// <summary>
/// Inspector のヘッダ（Active、名前、Static、Tag、Layer）。EntityInfo の窓口（<see cref="EntityInfoView"/>）で読み、
/// 変更はすべて <see cref="SetFieldsCommand"/> を <see cref="UndoStack"/> で実行する。
/// ランタイムへの送信は、シーンのデータの変更の通知を受ける経路が行う。
/// 名前は、入力中（<see cref="EditName"/>）は確定せず、<see cref="CommitName"/>（Enter かフォーカスが外れたとき）で Undo 1 回にする。
/// Static は保存と表示だけ。
/// </summary>
public sealed class EntityHeaderViewModel : ObservableObject, IDisposable
{
    private readonly SceneDocument _scene;
    private readonly EntityId _id;
    private readonly UndoStack _undo;
    private readonly LayerNames _layerNames;
    private readonly PlayValueStore? _playValues;
    private string? _pendingName;
    private bool _isTyping;
    private (bool IsActive, string Name, bool IsStatic, string Tag, int Layer) _notified;

    /// <param name="layerNames">Layer の一覧。null のときは、組み込みの 5 つだけになる。</param>
    /// <param name="playValues">再生中にランタイムが返した値。あれば、データの値より先にこの値を見せる（書き込み先は変えない）。</param>
    public EntityHeaderViewModel(
        SceneDocument scene, EntityId id, UndoStack undo, LayerNames? layerNames = null, PlayValueStore? playValues = null)
    {
        _scene = scene;
        _id = id;
        _undo = undo;
        _layerNames = layerNames ?? LayerNames.Default;
        _playValues = playValues;
        _notified = Shown();
        _scene.Changed += OnSceneChanged;
        if (_playValues is not null)
        {
            _playValues.Changed += OnPlayValuesChanged;
        }
    }

    /// <summary>
    /// 利用者が名前を打っている途中のとき真。真のあいだは、<see cref="Name"/> の変更を知らせない（届いた値で、打ちかけの文字を消さないため）。
    /// 偽に戻すと、今の名前を知らせる。
    /// </summary>
    public bool IsTyping
    {
        get => _isTyping;
        set
        {
            if (_isTyping == value)
            {
                return;
            }
            _isTyping = value;
            if (!value)
            {
                _notified.Name = Info.Name;
                OnPropertyChanged(nameof(Name));
            }
        }
    }

    public bool IsActive
    {
        get => Info.IsActive;
        set => Apply("isActive", Info.IsActive, value, JsonValue.Create(value));
    }

    /// <summary>入力中の文字があればそれ、なければデータの名前。セットすると入力して確定する（画面の結び付け用）。</summary>
    public string Name
    {
        get => _pendingName ?? Info.Name;
        set
        {
            EditName(value);
            CommitName();
        }
    }

    public bool IsStatic
    {
        get => Info.IsStatic;
        set => Apply("staticEditorFlags", Info.IsStatic, value, JsonValue.Create(value));
    }

    public string Tag
    {
        get => Info.Tag;
        set => Apply("tagString", Info.Tag, value, JsonValue.Create(value));
    }

    public LayerOption Layer
    {
        get => _layerNames.At(Info.Layer);
        set
        {
            // 一覧が替わって選んでいる項目が無くなると、WPF が null を書き込むことがある。
            if (value is not null)
            {
                Apply("layer", Info.Layer, value.Index, JsonValue.Create(value.Index));
            }
        }
    }

    public IReadOnlyList<string> TagChoices => TagLayerDefaults.Tags;

    /// <summary>名前のある Layer だけ（Unity と同じ）。</summary>
    public IReadOnlyList<LayerOption> LayerChoices => _layerNames.Named;

    /// <summary>名前の無い番号なら「Layer 6」。名前があれば空の文字列。一覧に無い値は、ドロップダウンの欄に出ないため。</summary>
    public string UnnamedLayerText => _layerNames.Named.Any(layer => layer.Index == Info.Layer) ? "" : Layer.Name;

    /// <summary>名前の入力中の文字を置く。データは変えず、Undo にも積まない。</summary>
    public void EditName(string text)
    {
        _pendingName = text;
    }

    /// <summary>入力中の名前をデータに確定する。入力が無いか、今の名前と同じなら何もしない（2 回呼んでも Undo は 1 回）。</summary>
    public void CommitName()
    {
        var text = _pendingName;
        _pendingName = null;
        // 確定したら、打っている途中ではない。
        var wasTyping = _isTyping;
        _isTyping = false;
        if (text is null)
        {
            if (wasTyping)
            {
                NotifyName();
            }
            return;
        }
        Apply("name", Info.Name, text, JsonValue.Create(text));
        NotifyName();
    }

    /// <summary>シーンの変更の通知の購読をやめる。</summary>
    public void Dispose()
    {
        _scene.Changed -= OnSceneChanged;
        if (_playValues is not null)
        {
            _playValues.Changed -= OnPlayValuesChanged;
        }
    }

    // 再生中の値が届いていれば、その値を見せる。同じ値かの判定も、見えている値で行う。
    private EntityInfoView Info =>
        new(_playValues?.FindComponent(_id, EntityInfoView.TypeName)
            ?? _scene.Find(_id)?.FindComponent(EntityInfoView.TypeName)
            ?? throw new InvalidOperationException($"EntityInfo の無いエンティティ: {_id}"));

    private (bool IsActive, string Name, bool IsStatic, string Tag, int Layer) Shown()
    {
        var info = Info;
        return (info.IsActive, info.Name, info.IsStatic, info.Tag, info.Layer);
    }

    private void NotifyName()
    {
        if (!_isTyping)
        {
            _notified.Name = Info.Name;
            OnPropertyChanged(nameof(Name));
        }
    }

    // どのコンポーネントの値が届いても呼ばれるので、変わった欄だけに知らせる。打ちかけの名前（_pendingName）は消さない。
    private void OnPlayValuesChanged()
    {
        // 選択が替わる途中で、エンティティが消えていることがある。
        if (_playValues?.FindComponent(_id, EntityInfoView.TypeName) is null && _scene.Find(_id)?.FindComponent(EntityInfoView.TypeName) is null)
        {
            return;
        }
        var before = _notified;
        var shown = Shown();
        _notified = shown with { Name = before.Name };
        if (shown.IsActive != before.IsActive)
        {
            OnPropertyChanged(nameof(IsActive));
        }
        if (shown.Name != before.Name)
        {
            NotifyName();
        }
        if (shown.IsStatic != before.IsStatic)
        {
            OnPropertyChanged(nameof(IsStatic));
        }
        if (shown.Tag != before.Tag)
        {
            OnPropertyChanged(nameof(Tag));
        }
        if (shown.Layer != before.Layer)
        {
            OnPropertyChanged(nameof(Layer));
            OnPropertyChanged(nameof(UnnamedLayerText));
        }
    }

    private void Apply<T>(string field, T current, T value, JsonNode? json)
    {
        if (EqualityComparer<T>.Default.Equals(current, value))
        {
            return;
        }
        _undo.Execute(SetFieldsCommand.Create(_scene, _id, EntityInfoView.TypeName, (field, json)));
    }

    // Undo や、ほかの操作がデータを変えたときに、画面を読み直す。
    private void OnSceneChanged(object? sender, SceneChangedEventArgs e)
    {
        if (e.Changes.Any(change => change is FieldsChanged fields && fields.Id == _id && fields.TypeName == EntityInfoView.TypeName))
        {
            _pendingName = null;
            _notified = Shown() with { Name = _notified.Name };
            OnPropertyChanged(nameof(IsActive));
            NotifyName();
            OnPropertyChanged(nameof(IsStatic));
            OnPropertyChanged(nameof(Tag));
            OnPropertyChanged(nameof(Layer));
            OnPropertyChanged(nameof(UnnamedLayerText));
        }
    }
}

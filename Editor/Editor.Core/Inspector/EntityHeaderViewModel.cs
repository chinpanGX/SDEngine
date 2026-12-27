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
    private string? _pendingName;

    /// <param name="layerNames">Layer の一覧。null のときは、組み込みの 5 つだけになる。</param>
    public EntityHeaderViewModel(SceneDocument scene, EntityId id, UndoStack undo, LayerNames? layerNames = null)
    {
        _scene = scene;
        _id = id;
        _undo = undo;
        _layerNames = layerNames ?? LayerNames.Default;
        _scene.Changed += OnSceneChanged;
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
        if (text is null)
        {
            return;
        }
        Apply("name", Info.Name, text, JsonValue.Create(text));
        OnPropertyChanged(nameof(Name));
    }

    /// <summary>シーンの変更の通知の購読をやめる。</summary>
    public void Dispose()
    {
        _scene.Changed -= OnSceneChanged;
    }

    private EntityInfoView Info =>
        new(_scene.Find(_id)?.FindComponent(EntityInfoView.TypeName)
            ?? throw new InvalidOperationException($"EntityInfo の無いエンティティ: {_id}"));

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
            OnPropertyChanged(nameof(IsActive));
            OnPropertyChanged(nameof(Name));
            OnPropertyChanged(nameof(IsStatic));
            OnPropertyChanged(nameof(Tag));
            OnPropertyChanged(nameof(Layer));
            OnPropertyChanged(nameof(UnnamedLayerText));
        }
    }
}

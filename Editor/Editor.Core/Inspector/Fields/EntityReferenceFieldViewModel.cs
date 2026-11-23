using System.ComponentModel;
using System.Text.Json.Nodes;
using SDEngine.Editor.Core.Data;
using SDEngine.Editor.Core.Inspector.Rows;

namespace SDEngine.Editor.Core.Inspector.Fields;

/// <summary>
/// エンティティ参照の欄（<c>ftype</c> が <c>ref</c>、<c>{"kind":"entity","requiredComponents":[…]}</c>。FR-INS-07。25_Inspector 3.4 節）。
/// エンティティ名か None を出す。Hierarchy の行のドロップ（<see cref="Drop"/>）と、選択リスト（シーンのエンティティの一覧。<see cref="CreatePicker"/>）の
/// どちらでも割り当てられる。受けるのは、<see cref="RequiredComponents"/> のコンポーネントをすべて持つエンティティだけ。
/// 値は <c>{"entity": GUID}</c>（U-04）で、None は null。割り当ては Undo 1 回。参照先が消えたら None と出す（値は触らない）。
/// 画面につなぐ間だけシーンの変更を見るので、使い終わったら <see cref="Dispose"/> する（持ち主の <c>ComponentInspectorViewModel</c> が行う）。
/// </summary>
public sealed class EntityReferenceFieldViewModel : FieldRowViewModel, IDisposable
{
    public EntityReferenceFieldViewModel(FieldViewModel field) : base(field)
    {
        if (field.Schema.Reference is not { Kind: Schema.ReferenceKind.Entity })
        {
            throw new ArgumentException($"エンティティ参照でないフィールド: {field.Name}", nameof(field));
        }
        field.PropertyChanged += OnFieldChanged;
        if (field.Owner.Scene is { } scene)
        {
            scene.Changed += OnSceneChanged;
        }
    }

    /// <summary>参照先が持っているべきコンポーネントの型名（型情報の <c>requiredComponents</c>）。</summary>
    public IReadOnlyList<string> RequiredComponents => Field.Schema.Reference!.RequiredComponents;

    /// <summary>値のエンティティの GUID。None と、形の違う値は null。参照先がシーンに無くても返す。</summary>
    public EntityId? Target
    {
        get
        {
            return Field.Value is JsonObject json && json["entity"] is JsonValue text && text.TryGetValue<string>(out var guid)
                && EntityId.TryParse(guid, out var id)
                ? id
                : null;
        }
    }

    /// <summary>参照先がシーンにあるか。履歴につないでいない（シーンが無い）ときは、値があれば true。</summary>
    public bool HasTarget => Target is { } id && (Field.Owner.Scene?.Contains(id) ?? true);

    /// <summary>欄の文字。参照先の名前、None か参照先が消えているときは「None (Entity)」。シーンが無いときは GUID。</summary>
    public string DisplayText
    {
        get
        {
            if (Target is not { } id || !HasTarget)
            {
                return "None (Entity)";
            }
            return Field.Owner.Scene is { } scene && scene.Find(id) is { } entity ? NameOf(entity) : id.ToString();
        }
    }

    /// <summary>ドロップで受けられるか（欄が編集できて、エンティティがシーンにあり、<see cref="RequiredComponents"/> をすべて持つとき）。</summary>
    public bool CanAccept(EntityId id)
    {
        return IsEnabled && Field.Owner.Scene?.Find(id) is { } entity
            && RequiredComponents.All(type => entity.FindComponent(type) is not null);
    }

    /// <summary>
    /// ドロップ（Hierarchy の行）。1 つだけで、受けられれば割り当てて true。複数、受けられないとき（コンポーネントが足りない）は何もせず false。
    /// </summary>
    public bool Drop(IReadOnlyList<EntityId> ids)
    {
        if (ids.Count != 1 || !CanAccept(ids[0]))
        {
            return false;
        }
        Assign(ids[0]);
        return true;
    }

    /// <summary>割り当てる（None は null）。Undo 1 回。</summary>
    public void Assign(EntityId? id)
    {
        CommitValue(id is { } value ? new JsonObject { ["entity"] = value.ToString() } : null);
    }

    /// <summary>選択リスト。<see cref="RequiredComponents"/> を持つシーンのエンティティだけが並ぶ。</summary>
    public AssetPickerViewModel CreatePicker()
    {
        return new AssetPickerViewModel(
            "Select Entity",
            text => FindCandidates(text),
            value => Assign(value is EntityId id ? id : null));
    }

    public void Dispose()
    {
        Field.PropertyChanged -= OnFieldChanged;
        if (Field.Owner.Scene is { } scene)
        {
            scene.Changed -= OnSceneChanged;
        }
    }

    private IReadOnlyList<PickerItem> FindCandidates(string text)
    {
        if (Field.Owner.Scene is not { } scene)
        {
            return [];
        }
        var terms = text.Split((char[]?)null, StringSplitOptions.RemoveEmptyEntries);
        return
        [
            .. scene.Entities()
                .Where(entity => CanAccept(entity.Id))
                .Select(entity => new PickerItem(NameOf(entity), string.Empty, entity.Id))
                .Where(item => terms.All(term => item.Name.Contains(term, StringComparison.OrdinalIgnoreCase))),
        ];
    }

    private static string NameOf(EntityData entity)
    {
        return entity.FindComponent(EntityInfoView.TypeName) is { } info ? new EntityInfoView(info).Name : entity.Id.ToString();
    }

    private void OnFieldChanged(object? sender, PropertyChangedEventArgs e)
    {
        if (e.PropertyName == nameof(FieldViewModel.Value))
        {
            Notify();
        }
    }

    private void OnSceneChanged(object? sender, SceneChangedEventArgs e)
    {
        Notify();
    }

    private void Notify()
    {
        OnPropertyChanged(nameof(Target));
        OnPropertyChanged(nameof(HasTarget));
        OnPropertyChanged(nameof(DisplayText));
    }
}

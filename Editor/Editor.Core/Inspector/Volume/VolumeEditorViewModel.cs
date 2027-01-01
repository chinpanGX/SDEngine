using System.Text.Json.Nodes;
using CommunityToolkit.Mvvm.Input;
using SDEngine.Editor.Core.Assets;
using SDEngine.Editor.Core.Data;
using SDEngine.Editor.Core.Inspector.Fields;
using SDEngine.Editor.Core.Inspector.Rows;
using SDEngine.Editor.Core.Project;
using SDEngine.Editor.Core.Registration;
using SDEngine.Editor.Core.Undo;

namespace SDEngine.Editor.Core.Inspector.Volume;

/// <summary>
/// Volume コンポーネントの手書きの Inspector（属性で自己登録する）。
/// 行の並びは、型情報の順に、Mode、（Local のときの Shape、Blend Distance）、Weight、Priority、<see cref="Profile"/>（名前と [New] [Clone]）、
/// （Local のときの Center、Size、Radius）、最後に <see cref="Overrides"/>（オーバーライドの一覧と [Add Override]）。
/// Mode、Weight、Priority などの値の行は、型情報からの自動表示の部品を使い、確定は Undo 1 回（<c>SetFieldsCommand</c>）。
/// Profile の編集は、メモリ上の Profile に入れる（未保存の印が付き、保存の操作でファイルに書く）。
/// </summary>
/// <remarks>
/// 使うには、<see cref="ComponentEditContext"/> に型情報（<c>Schema</c>）と Profile の置き場（<c>Profiles</c>）が要る。
/// 無いときは <see cref="IsAvailable"/> が偽で、Volume は型情報からの自動表示になる（Profile の欄は文字列）。
/// </remarks>
[CustomEditor(TypeName)]
public sealed class VolumeEditorViewModel : ICustomComponentEditor
{
    public const string TypeName = "Volume";

    /// <summary>Profile のパスのフィールド名（型情報の名前）。</summary>
    public const string ProfileField = "profile";

    private readonly ComponentData _data;
    private readonly ComponentEditContext _context;
    private readonly VolumeProfileStore _store;
    private readonly ComponentInspectorViewModel _body;
    private string _loadedProfile = string.Empty;

    /// <summary>この手書きの Inspector が作れるか（<see cref="CustomEditorFactory"/> が、作る前に調べる）。</summary>
    public static bool IsAvailable(ComponentEditContext? context)
    {
        return context is { Schema: { } schema, Profiles: not null } && schema.FindComponent(TypeName) is not null;
    }

    public VolumeEditorViewModel(ComponentData data, ComponentEditContext? context)
    {
        if (!IsAvailable(context))
        {
            throw new ArgumentException("Volume の Inspector には、型情報と Profile の置き場を持つ文脈が要る", nameof(context));
        }
        _data = data;
        _context = context!;
        _store = _context.Profiles!;
        var schema = _context.Schema!;
        // 値の行は、型情報からの自動表示の部品を使う。Volume 自身の手書きの Inspector は、探さない（自分を作り直さない）。
        _body = new ComponentInspectorViewModel(schema.FindComponent(TypeName)!, data, _context, schema, allowCustomEditor: false);

        Overrides = new VolumeOverridesRowViewModel(_context.Undo, schema, _context.Browser, _context.Assets);
        Profile = new VolumeProfileRowViewModel(
            new RelayCommand(NewProfile), new RelayCommand(CloneProfile, () => Profile?.HasProfile == true),
            AssignProfile, _context.Assets);
        Rows = BuildRows();
        Reload();
        _context.Scene.Changed += OnSceneChanged;
        if (_context.PlayValues is { } playValues)
        {
            playValues.Changed += OnPlayValuesChanged;
        }
    }

    /// <summary>画面に出す行の並び。</summary>
    public IReadOnlyList<InspectorRowViewModel> Rows { get; }

    public EnumFieldViewModel Mode => _body.Field<EnumFieldViewModel>("mode");

    public FloatFieldViewModel Weight => _body.Field<FloatFieldViewModel>("weight");

    public FloatFieldViewModel Priority => _body.Field<FloatFieldViewModel>("priority");

    /// <summary>Profile の行（パス、名前、[New]、[Clone]）。</summary>
    public VolumeProfileRowViewModel Profile { get; }

    /// <summary>オーバーライドの一覧と [Add Override]。</summary>
    public VolumeOverridesRowViewModel Overrides { get; }

    /// <summary>Volume の値の行（Mode、Weight など）を、名前で引く。Profile の行は <see cref="Profile"/>。</summary>
    /// <exception cref="KeyNotFoundException">その名前の行が無いとき。</exception>
    public T Field<T>(string name) where T : FieldRowViewModel
    {
        return _body.Field<T>(name);
    }

    public void Dispose()
    {
        _context.Scene.Changed -= OnSceneChanged;
        if (_context.PlayValues is { } playValues)
        {
            playValues.Changed -= OnPlayValuesChanged;
        }
        Overrides.Dispose();
        Profile.Dispose();
        _body.Dispose();
    }

    private List<InspectorRowViewModel> BuildRows()
    {
        var rows = new List<InspectorRowViewModel>();
        foreach (var row in _body.Rows)
        {
            // profile の欄は、文字列の欄でなく、名前と [New] [Clone] の行にする。
            rows.Add(row is FieldRowViewModel { Name: ProfileField } ? Profile : row);
        }
        rows.Add(Overrides);
        return rows;
    }

    // Volume の profile のパスから Profile を引き、Profile の行とオーバーライドの一覧に渡す。
    private void Reload()
    {
        var path = ShownProfile();
        _loadedProfile = path;
        var profile = _store.Find(path, out var error);
        Profile.Update(path, profile, error, _store.WasDeleted(path));
        Overrides.SetProfile(profile);
    }

    // 再生中の profile が届いていれば、その値を見せる。同じ値かの判定も、見えている値で行う。
    private string ShownProfile()
    {
        return JsonValues.GetString(
            _context.PlayValues is { } playValues && playValues.TryGet(_context.Entity, TypeName, ProfileField, out var running)
                ? running
                : _data.Get(ProfileField));
    }

    // どのコンポーネントの値が届いても呼ばれる。同じ profile で引き直すと、オーバーライドの欄で打っている文字が消える。
    private void OnPlayValuesChanged()
    {
        if (ShownProfile() != _loadedProfile)
        {
            Reload();
        }
    }

    private void NewProfile()
    {
        var path = ProfileFileNamer.NewPath(_context.Scene.FilePath, EntityName(), _store.Exists);
        _context.Undo.Execute(VolumeInspectorCommands.AssignNewProfile(_context, _store, path, source: null));
    }

    // 既にある Profile を割り当てる（ドロップ、選択リスト）。profile は GUID の文字列、None は空の文字。同じ値なら Undo に積まない。
    private void AssignProfile(AssetDragData? data)
    {
        var value = data is null ? string.Empty : data.Guid.ToString();
        if (ShownProfile() == value)
        {
            return;
        }
        _context.Undo.Execute(SetFieldsCommand.Create(_context.Scene, _context.Entity, TypeName, (ProfileField, JsonValue.Create(value))));
    }

    private void CloneProfile()
    {
        if (Profile.Profile is not { } source)
        {
            return;
        }
        // Profile.Path は GUID の文字列のことがあるので、パスに直してから複製の名前を決める。
        var path = ProfileFileNamer.ClonePath(_store.ResolvePath(Profile.Path) ?? Profile.Path, _store.Exists);
        _context.Undo.Execute(VolumeInspectorCommands.AssignNewProfile(_context, _store, path, source));
    }

    private string EntityName()
    {
        return _context.Scene.Find(_context.Entity)?.FindComponent(EntityInfoView.TypeName) is { } info
            ? new EntityInfoView(info).Name
            : string.Empty;
    }

    // profile のパスが変わったとき（編集、Undo、Redo、ランタイムからの変更）に、Profile を引き直す。
    private void OnSceneChanged(object? sender, SceneChangedEventArgs e)
    {
        if (e.Changes.Any(change => change is FieldsChanged fields && fields.Id == _context.Entity && fields.TypeName == TypeName
                                    && fields.Paths.Any(path => path == ProfileField || path.StartsWith(ProfileField + ".", StringComparison.Ordinal))))
        {
            Reload();
        }
    }
}

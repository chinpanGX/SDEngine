using System.Text.Json.Nodes;
using System.Windows.Input;
using CommunityToolkit.Mvvm.ComponentModel;
using CommunityToolkit.Mvvm.Input;
using SDEngine.Editor.Core.Data;
using SDEngine.Editor.Core.Inspector.Fields;
using SDEngine.Editor.Core.Inspector.Rows;
using SDEngine.Editor.Core.Prefab;
using SDEngine.Editor.Core.Schema;
using SDEngine.Editor.Core.Undo;

namespace SDEngine.Editor.Core.Inspector;

/// <summary>
/// Inspector の 1 行。表示するか、使えるか、参照の種類、Volume の override までを持つ。
/// WPF の部品と画面は別に作る。
/// </summary>
public sealed class FieldViewModel : ObservableObject
{
    private readonly ComponentInspectorViewModel _owner;
    private readonly ComponentData _data;
    private bool _isVisible = true;
    private bool _isEnabled = true;
    private JsonNode? _notified;
    private bool _notifiedOverride;

    internal FieldViewModel(ComponentInspectorViewModel owner, FieldSchema schema, ComponentData data)
    {
        _owner = owner;
        _data = data;
        Schema = schema;
        // Volume のフィールドは {"override", "value"}。型情報の既定値の形で見分ける。
        HasOverride = IsOverrideShape(schema.DefaultValue) || IsOverrideShape(data.Get(schema.Name));
        Remember();
    }

    public FieldSchema Schema { get; }

    public string Name => Schema.Name;

    /// <summary>コンポーネントの持ち主。型ごとの部品が、確定と Undo、enum の値の一覧を引くために使う。</summary>
    internal ComponentInspectorViewModel Owner => _owner;

    /// <summary>データにこのフィールドの値があるとき（型情報に足されたばかりのフィールドは無い）。</summary>
    internal bool IsStored => _data.Values.ContainsKey(Name);

    /// <summary><see cref="Undo.SetFieldsCommand"/> に渡す、値の場所。Volume のフィールドは value だけを書き換える。</summary>
    internal string ValuePath => HasOverride ? Name + ".value" : Name;

    /// <summary>ref のフィールドの参照の種類。ref でなければ null。</summary>
    public ReferenceSchema? Reference => Schema.Reference;

    /// <summary>Volume のフィールドは、override のチェックと値の 2 つを 1 行に持つ。</summary>
    public bool HasOverride { get; }

    public bool IsOverridden => HasOverride && Stored()?["override"]?.GetValue<bool>() == true;

    /// <summary>今の値。Volume のフィールドは、{"override", "value"} の value を返す。再生中にランタイムが返した値があれば、その値（表示だけ。データは変えない）。</summary>
    public JsonNode? Value => !HasOverride && _owner.TryGetPlayValue(Name, out var played) ? played : HasOverride ? Stored()?["value"] : Raw();

    public bool IsVisible
    {
        get => _isVisible;
        private set => SetProperty(ref _isVisible, value);
    }

    public bool IsEnabled
    {
        get => _isEnabled;
        private set => SetProperty(ref _isEnabled, value);
    }

    /// <summary>Volume のフィールドでは value だけを書き換え、override は変えない。</summary>
    public void SetValue(JsonNode? value)
    {
        var copy = value?.DeepClone();
        if (HasOverride)
        {
            EnsureStored()["value"] = copy;
            _data.Touch();
        }
        else
        {
            _data.Set(Name, copy);
        }
        Remember();
        OnPropertyChanged(nameof(Value));
        // 条件は同じコンポーネントのほかの行の値を見るので、全行を計算し直す。
        _owner.Refresh();
    }

    /// <exception cref="InvalidOperationException">Volume のフィールドでないとき。</exception>
    public void SetOverride(bool isOverridden)
    {
        if (!HasOverride)
        {
            throw new InvalidOperationException($"override を持たないフィールド: {Name}");
        }
        EnsureStored()["override"] = JsonValue.Create(isOverridden);
        _data.Touch();
        _notifiedOverride = isOverridden;
        OnPropertyChanged(nameof(IsOverridden));
    }

    /// <summary>データが Undo やリセットで外から書き換えられたとき、値を読み直させる。</summary>
    internal void NotifyDataChanged()
    {
        Remember();
        OnPropertyChanged(nameof(Value));
        OnPropertyChanged(nameof(IsOverridden));
    }

    /// <summary>見えている値が、最後に知らせた値と違うときだけ知らせる。知らせたら真。</summary>
    internal bool NotifyIfChanged()
    {
        if (IsOverridden == _notifiedOverride && JsonNode.DeepEquals(Value, _notified))
        {
            return false;
        }
        NotifyDataChanged();
        return true;
    }

    private void Remember()
    {
        _notified = Value?.DeepClone();
        _notifiedOverride = IsOverridden;
    }

    internal void Refresh(Func<string, JsonNode?> getValue)
    {
        IsVisible = Schema.VisibleIf?.Evaluate(getValue) ?? true;
        IsEnabled = Schema.EnabledIf?.Evaluate(getValue) ?? true;
    }

    private static bool IsOverrideShape(JsonNode? node)
    {
        return node is JsonObject { Count: 2 } json
            && json["override"] is JsonValue flag && flag.TryGetValue<bool>(out _)
            && json.ContainsKey("value");
    }

    private JsonNode? Raw()
    {
        // データに無いフィールド（型情報に足されたばかり）は、既定値として見せる。
        return _data.Values.TryGetValue(Name, out var stored) ? stored : Schema.DefaultValue;
    }

    private JsonObject? Stored()
    {
        return Raw() as JsonObject;
    }

    private JsonObject EnsureStored()
    {
        if (_data.Values.TryGetValue(Name, out var stored) && stored is JsonObject json)
        {
            return json;
        }
        var created = Schema.DefaultValue?.DeepClone().AsObject()
            ?? throw new InvalidOperationException($"override の形の既定値が無い: {Name}");
        _data.Set(Name, created);
        return created;
    }
}

/// <summary>
/// 1 つのコンポーネントの折りたたみヘッダと、行の ViewModel。
/// 型情報の全フィールドの <see cref="FieldViewModel"/>（<see cref="Fields"/>。<c>enabled</c> を含む）と、
/// 画面に出す行の並び（<see cref="Rows"/>。<c>enabled</c> を除く）を持つ。
/// 有効チェック、Reset、Remove は、<see cref="ComponentEditContext"/> の Undo の履歴に積むコマンドとして行う。
/// 文脈が無いとき（型情報だけで作ったとき）は、Reset、Remove、ヘルプを無効にする。
/// </summary>
public sealed class ComponentInspectorViewModel : ObservableObject, IDisposable
{
    /// <summary>有効チェックを表すフィールドの名前（bool。Unity の Behaviour.enabled と同じ）。</summary>
    public const string EnabledFieldName = "enabled";

    private IDisposable? _dragHold;
    // 最後に始めたドラッグ。終わっていても持っている。
    private FieldDragSession? _drag;

    private const string CanvasScalerType = "CanvasScaler";
    private const string UnusedScalerNotice = "World Space の Canvas では使いません";

    private readonly ComponentSchema _schema;
    private readonly ComponentData _data;
    private readonly ComponentEditContext? _context;
    private readonly IFieldEditSink? _sink;
    private readonly AssetReferenceCatalog? _assets;
    private readonly SceneDocument? _scene;
    private readonly Dictionary<string, FieldViewModel> _fieldsByName = [];
    private readonly Dictionary<string, FieldRowViewModel> _rowsByName = [];
    private readonly Uri? _helpUrl;
    private bool _isExpanded = true;
    private bool _isUnusedScaler;
    private string _meshColliderNotice;

    /// <param name="allowCustomEditor">偽のとき、手書きの Inspector を探さない（手書きの Inspector が、中で型情報からの自動表示を使うとき）。</param>
    /// <param name="sink">編集を、シーンのコンポーネントでなく別の入れ物（Volume Profile）に書くとき。無ければシーンに書く。</param>
    /// <param name="assets">文脈が無い（別の入れ物に書く）ときの、アセット参照の欄の窓口。文脈があればその <c>Assets</c> を使う。</param>
    /// <param name="scene">文脈が無い（構造体の中の欄を作る）ときの、エンティティの参照の欄が使うシーン。文脈があればその <c>Scene</c> を使う。</param>
    internal ComponentInspectorViewModel(
        ComponentSchema schema, ComponentData data, ComponentEditContext? context = null, SchemaDocument? document = null,
        bool allowCustomEditor = true, IFieldEditSink? sink = null, AssetReferenceCatalog? assets = null, SceneDocument? scene = null)
    {
        _sink = sink;
        _assets = assets;
        _scene = scene;
        Document = document;
        _schema = schema;
        _data = data;
        _context = context;
        TypeName = schema.TypeName;
        DisplayName = DisplayNames.Nicify(schema.TypeName);
        var fields = new List<FieldViewModel>();
        foreach (var field in schema.Fields)
        {
            var row = new FieldViewModel(this, field, data);
            fields.Add(row);
            _fieldsByName[field.Name] = row;
        }
        Fields = fields;
        _isUnusedScaler = IsUnusedScaler();
        _meshColliderNotice = FindMeshColliderNotice();
        HasEnabledToggle = _fieldsByName.TryGetValue(EnabledFieldName, out var enabled) && enabled.Schema.FieldType == "bool";
        // 手書きの Inspector（Transform など）があれば、その行を使う。無ければ、型情報から自動で作る。
        CustomEditor = allowCustomEditor ? CustomEditorFactory.TryCreate(schema.TypeName, data, context) : null;
        // 別の入れ物に書くとき（Volume のオーバーライド）は、行を持ち主（VolumeComponentViewModel）が作る。
        Rows = CustomEditor?.Rows ?? (sink is null ? BuildRows(fields) : []);

        _helpUrl = UnityManualLink.GetUrl(schema.TypeName);
        ResetCommand = new RelayCommand(Reset, () => _context is not null);
        // Transform は Unity と同じく外せない。
        RemoveCommand = new RelayCommand(Remove, () => _context is not null && TypeName != TransformView.TypeName);
        ApplyToPrefabCommand = new RelayCommand(() => _context?.ChangePrefabOverride(TypeName, null, true), IsPrefabInstance);
        RevertToPrefabCommand = new RelayCommand(() => _context?.ChangePrefabOverride(TypeName, null, false), IsPrefabInstance);
        OpenHelpCommand = new RelayCommand(OpenHelp, () => _context?.Browser is not null && _helpUrl is not null);

        if (_context is not null)
        {
            _context.Scene.Changed += OnSceneChanged;
            if (_context.PlayValues is { } playValues)
            {
                playValues.Changed += OnPlayValuesChanged;
            }
        }
        Refresh();
    }

    public string TypeName { get; }

    /// <summary>ヘッダの名前。型名を <see cref="DisplayNames.Nicify"/> にしたもの（MeshRenderer は「Mesh Renderer」）。</summary>
    public string DisplayName { get; }

    /// <summary>折りたたみの状態。選択を替えると作り直すので、開いた状態に戻る。</summary>
    public bool IsExpanded
    {
        get => _isExpanded;
        set => SetProperty(ref _isExpanded, value);
    }

    /// <summary>型情報に <c>enabled</c> という名前の bool のフィールドがあるとき。行は作らず、ヘッダのチェックにする。</summary>
    public bool HasEnabledToggle { get; }

    /// <summary>ヘッダのチェック。切り替えは、<c>enabled</c> の <see cref="SetFieldsCommand"/> 1 つ（Undo 1 回）。チェックが無いコンポーネントは true。</summary>
    public bool IsEnabled
    {
        get => !HasEnabledToggle || (_fieldsByName[EnabledFieldName].Value is JsonValue value && value.TryGetValue<bool>(out var flag) && flag);
        set
        {
            if (!HasEnabledToggle || value == IsEnabled)
            {
                return;
            }
            var node = JsonValue.Create(value);
            if (_context is null)
            {
                _fieldsByName[EnabledFieldName].SetValue(node);
                OnPropertyChanged();
                return;
            }
            // 通知（IsEnabled）は、データの変更の通知を受けた OnSceneChanged が出す（Undo、Redo でも同じ）。
            _context.Undo.Execute(SetFieldsCommand.Create(_context.Scene, _context.Entity, TypeName, (EnabledFieldName, node)));
        }
    }

    /// <summary>⋮ メニューの Reset。全フィールドを型情報の既定値にする <see cref="SetFieldsCommand"/> 1 つ（Undo 1 回）。</summary>
    public ICommand ResetCommand { get; }

    /// <summary>⋮ メニューの Remove（<see cref="RemoveComponentCommand"/>）。Transform は外せない（CanExecute が false）。</summary>
    public ICommand RemoveCommand { get; }

    /// <summary>右クリックメニューの Apply to Prefab。このコンポーネントの上書きを、元の Prefab に書く。Prefab のインスタンスでだけ押せる。</summary>
    public IRelayCommand ApplyToPrefabCommand { get; }

    /// <summary>右クリックメニューの Revert。このコンポーネントの上書きを捨てて、元の Prefab の値に戻す。Prefab のインスタンスでだけ押せる。</summary>
    public IRelayCommand RevertToPrefabCommand { get; }

    /// <summary>(?)。Unity のマニュアルの同名のページを既定のブラウザで開く。表に無い型は CanExecute が false（<see cref="UnityManualLink"/>）。</summary>
    public ICommand OpenHelpCommand { get; }

    /// <summary>
    /// 手書きの Inspector（<see cref="ICustomComponentEditor"/>）。型情報からの自動表示のコンポーネントは null。
    /// このときの <see cref="Rows"/> は、その行。
    /// </summary>
    public ICustomComponentEditor? CustomEditor { get; }

    /// <summary>画面に出す行の並び（型情報の順。<c>enabled</c> のヘッダのチェックは含まない）。</summary>
    public IReadOnlyList<InspectorRowViewModel> Rows { get; }

    /// <summary>型情報の全フィールド（<c>enabled</c> も含む）。</summary>
    public IReadOnlyList<FieldViewModel> Fields { get; }

    /// <summary>
    /// その名前のフィールドの行を、型ごとの部品（<see cref="FloatFieldViewModel"/> など）として返す。
    /// 行を作らないフィールド（<c>hideInInspector</c>、ヘッダのチェックの <c>enabled</c>、参照と並び）は見つからない。
    /// </summary>
    /// <exception cref="KeyNotFoundException">その名前の行が無いとき。</exception>
    /// <exception cref="InvalidCastException">行が <typeparamref name="T"/> でないとき。</exception>
    public T Field<T>(string name) where T : FieldRowViewModel
    {
        if (!_rowsByName.TryGetValue(name, out var row))
        {
            throw new KeyNotFoundException($"{TypeName} に行が無いフィールド: {name}");
        }
        return row as T ?? throw new InvalidCastException($"{TypeName}.{name} の行は {row.GetType().Name}（{typeof(T).Name} ではない）");
    }

    /// <exception cref="KeyNotFoundException">型情報に無いフィールド名のとき。</exception>
    public FieldViewModel Field(string name)
    {
        return _fieldsByName.TryGetValue(name, out var row)
            ? row
            : throw new KeyNotFoundException($"{TypeName} に無いフィールド: {name}");
    }

    public void Dispose()
    {
        // ドラッグの途中で欄が作り直されると、ドラッグの終わりが来ないことがある。履歴のまとまりも、ここで閉じる。
        _drag?.Abandon();
        _dragHold?.Dispose();
        CustomEditor?.Dispose();
        foreach (var row in _rowsByName.Values.OfType<IDisposable>())
        {
            row.Dispose();
        }
        if (_context is not null)
        {
            _context.Scene.Changed -= OnSceneChanged;
            if (_context.PlayValues is { } playValues)
            {
                playValues.Changed -= OnPlayValuesChanged;
            }
        }
    }

    /// <summary>enum の値の一覧を引くための、型情報の全体。型情報のコンポーネント 1 つだけで作ったときは null。</summary>
    internal SchemaDocument? Document { get; }

    /// <summary>アセット参照の欄が名前と選択リストを引く窓口。履歴につないでいない、またはプロジェクトが無いときは null。</summary>
    internal AssetReferenceCatalog? Assets => _context?.Assets ?? _assets;

    /// <summary>LayerMask の欄が使う Layer の一覧。履歴につないでいないときは、組み込みの 5 つだけ。</summary>
    internal LayerNames Layers => _context?.Layers ?? LayerNames.Default;

    /// <summary>アセット参照の欄から、アセットを Inspector で開く窓口。無いときは null。</summary>
    internal Action<string>? OpenAsset => _context?.OpenAsset;

    /// <summary>VRM のマテリアルを MToon の Inspector で開く窓口。無いときは null。</summary>
    internal Action<string, int>? OpenVrmMaterial => _context?.OpenVrmMaterial;

    /// <summary>エンティティ参照の欄が、参照先の名前と選択リストを引くシーン。履歴につないでいないときは null。</summary>
    internal SceneDocument? Scene => _context?.Scene ?? _scene;

    /// <summary>
    /// 行からの確定。履歴につないであれば、<see cref="SetFieldsCommand"/> 1 つ（Undo 1 回）として実行し、つないでなければ値だけを書き換える。
    /// 今の値と同じなら何もしない（空の Undo の項目を積まない）。
    /// </summary>
    internal void CommitField(FieldViewModel field, JsonNode? value)
    {
        if (SchemaJson.ValuesEqual(field.Value, value))
        {
            return;
        }
        if (!CanEdit(field))
        {
            // 履歴につないであるのに、データに値が無いフィールド（型情報に足されたばかり）は、SetFieldsCommand が書けない。
            // 直接書くと Undo にも Changed にも載らないので、編集を受け付けない（行は無効になる）。
            return;
        }
        if (Undo is not { } undo)
        {
            field.SetValue(value);
            return;
        }
        undo.Execute(CreateSetCommand(field, value));
    }

    /// <summary>
    /// 数の配列（ベクトル、色）の確定で、変えた成分だけを書くとき真。
    /// 再生中の値を見せているあいだだけ。配列の全体を書くと、ほかの成分の再生中の値がデータに入るため。
    /// データが要素の数の合う配列でないときは、成分の道が引けないので偽。
    /// </summary>
    internal bool WritesComponents(FieldViewModel field, int count)
    {
        return _sink is null && _context is { } context && !field.HasOverride && context.ShowsPlayValues(TypeName)
            && _data.Get(field.Name) is JsonArray stored && stored.Count == count;
    }

    /// <summary>
    /// <paramref name="next"/> のうち、見えている値（<paramref name="shown"/>）と違う成分だけを、<see cref="SetFieldsCommand"/> 1 つで書く。
    /// <see cref="WritesComponents"/> が真のときだけ呼ぶ。
    /// </summary>
    internal void CommitFieldComponents(FieldViewModel field, IReadOnlyList<float> shown, IReadOnlyList<float> next)
    {
        var context = _context!;
        var written = JsonValues.ToArray(next);
        var changed = Enumerable.Range(0, next.Count)
            .Where(index => !next[index].Equals(shown[index]))
            .Select(index => ($"{field.Name}.{index}", written[index]?.DeepClone()))
            .ToArray();
        if (changed.Length > 0 && CanEdit(field))
        {
            context.Undo.Execute(SetFieldsCommand.Create(context.Scene, context.Entity, TypeName, changed));
        }
    }

    /// <summary>編集を積む履歴。履歴につないでいないときは null。</summary>
    internal UndoStack? Undo => _sink?.Undo ?? _context?.Undo;

    /// <summary>フィールドの値を変えるコマンド。履歴（<see cref="Undo"/>）につないであるときだけ使える。</summary>
    internal IUndoableCommand CreateSetCommand(FieldViewModel field, JsonNode? value)
    {
        return _sink?.CreateSetValue(field, value) ?? CreateContextCommand(_context!, field, value);
    }

    // 履歴の項目は、time と orbitTilt のときだけ Sun Source の回転も含む。
    private IUndoableCommand CreateContextCommand(ComponentEditContext context, FieldViewModel field, JsonNode? value)
    {
        var set = SetFieldsCommand.Create(context.Scene, context.Entity, TypeName, (field.ValuePath, value));
        return TypeName == TimeOfDaySunEdit.TypeName
            ? TimeOfDaySunEdit.Wrap(context.Scene, context.Entity, field.ValuePath, value, set)
            : set;
    }

    internal void ChangePrefabOverride(string fieldName, bool apply)
    {
        _context?.ChangePrefabOverride(TypeName, fieldName, apply);
    }

    private bool IsPrefabInstance()
    {
        return _context is { Prefabs: not null } context && context.Scene.Find(context.Entity)?.PrefabLink is not null;
    }

    /// <summary>Prefab のインスタンスで、このフィールドが元の Prefab から上書きされているか。履歴につないでいないときは偽。</summary>
    internal bool IsPrefabOverride(string fieldName)
    {
        return _context is { } context && context.Scene.Find(context.Entity) is { } entity
            && PrefabOverrides.IsOverridden(entity, TypeName, fieldName);
    }

    /// <summary>Prefab のインスタンスに足したコンポーネントか（元の Prefab には無い）。見出しに印を出す。</summary>
    public bool IsAddedToPrefab => _context is { } context && context.Scene.Find(context.Entity) is { } entity
        && PrefabOverrides.IsAddedComponent(entity, TypeName);

    /// <summary>
    /// 見出しと行の間に出す注意の文。無ければ空。
    /// World Space の Canvas は Canvas Scaler を使わないので、その Canvas Scaler で文を返す。
    /// 使えない組の Mesh Collider でも文を返す。こちらは、欄を無効にしない（直すのに欄が要るため）。
    /// </summary>
    public string Notice => _isUnusedScaler ? UnusedScalerNotice : _meshColliderNotice;

    /// <summary>行の編集を受け付けるか。履歴につないでいないときは常に可。つないでいるときは、データに値があるときだけ。</summary>
    internal bool CanEdit(FieldViewModel field)
    {
        // Volume のオーバーライドは、override のチェックが外れた行を編集できない。
        return _sink is not null ? _sink.CanEdit && (!field.HasOverride || field.IsOverridden) : _context is null || (field.IsStored && !_isUnusedScaler);
    }

    internal FieldDragSession BeginFieldDrag(FieldViewModel field)
    {
        // ドラッグのあいだは、届いた値を止める。スライダーに届いた値が、利用者の操作として書かれるため。
        _dragHold?.Dispose();
        _dragHold = _context?.HoldPlayValues?.Invoke(TypeName);
        _drag = _sink is not null
            ? new FieldDragSession(field, _sink.Undo, value => _sink.CreateSetValue(field, value), storedInData: true, _dragHold)
            : _context is null
                ? new FieldDragSession(field, _context, TypeName)
                : new FieldDragSession(field, _context.Undo, value => CreateContextCommand(_context, field, value), field.IsStored, _dragHold);
        return _drag;
    }

    /// <summary>
    /// データが外から入れ替わったとき（持ち主が、入れ物の変更を写し直したあと）、値と条件付き表示を読み直させる。
    /// </summary>
    internal void NotifyDataReplaced()
    {
        foreach (var field in Fields)
        {
            field.NotifyDataChanged();
        }
        Refresh();
    }

    private IReadOnlyList<InspectorRowViewModel> BuildRows(List<FieldViewModel> fields)
    {
        var rows = new List<InspectorRowViewModel>();
        foreach (var field in fields)
        {
            var schema = field.Schema;
            // enabled はヘッダのチェック。hideInInspector は行を作らない。
            if ((HasEnabledToggle && field.Name == EnabledFieldName) || schema.Meta.HideInInspector)
            {
                continue;
            }
            // 参照と並びの行は、アセット参照の欄として作る。要素がアセット参照でない並びは、使う型が出るまで行を作らない。
            var row = CreateReferenceRow(field);
            if (row is null && (schema.Reference is not null || schema.FieldType is "ref" or "list"))
            {
                continue;
            }
            if (schema.Meta.Header.Length > 0)
            {
                rows.Add(new HeaderRowViewModel(field));
            }
            row ??= FieldRowFactory.Create(field);
            rows.Add(row);
            _rowsByName[field.Name] = row;
        }
        return rows;
    }

    // ftype が ref の欄（アセット、エンティティ）と、要素がアセット参照の並び。ほかは null。
    private static FieldRowViewModel? CreateReferenceRow(FieldViewModel field)
    {
        var schema = field.Schema;
        if (schema.FieldType == "ref")
        {
            return schema.Reference?.Kind switch
            {
                ReferenceKind.Asset => new AssetReferenceFieldViewModel(field),
                ReferenceKind.Entity => new EntityReferenceFieldViewModel(field),
                _ => null,
            };
        }
        if (schema.FieldType == "list" && schema.Element is { FieldType: "ref", Reference.Kind: ReferenceKind.Asset })
        {
            return new AssetReferenceListFieldViewModel(field);
        }
        return null;
    }

    internal void Refresh()
    {
        foreach (var row in Fields)
        {
            row.Refresh(GetConditionValue);
        }
        ApplyUnits();
    }

    /// <summary>
    /// 単位が別のフィールドの値で変わる行（Light の Intensity は Type ごと）に、単位を付け直す。
    /// 型情報の <c>meta.unit</c> には Type ごとの値を持たせない。
    /// </summary>
    private void ApplyUnits()
    {
        if (TypeName == LightIntensityUnits.LightType
            && _rowsByName.TryGetValue(LightIntensityUnits.IntensityField, out var row) && row is FloatFieldViewModel intensity
            && _fieldsByName.TryGetValue(LightIntensityUnits.TypeField, out var type))
        {
            intensity.SetUnit(LightIntensityUnits.For(JsonValues.GetString(type.Value)));
        }
    }

    private void Reset()
    {
        var context = _context!;
        // データに無いフィールド（型情報に足されたばかり）は、書けないので飛ばす。見た目は既定値のまま。
        var defaults = _schema.Fields
            .Where(field => _data.Values.ContainsKey(field.Name))
            .Select(field => (field.Name, field.DefaultValue))
            .ToArray();
        context.Undo.Execute(SetFieldsCommand.Create(context.Scene, context.Entity, TypeName, defaults));
    }

    private void Remove()
    {
        var context = _context!;
        context.Undo.Execute(new RemoveComponentCommand(context.Scene, context.Entity, TypeName));
    }

    private void OpenHelp()
    {
        _context!.Browser!.Open(_helpUrl!);
    }

    internal JsonNode? PlayValueOf(string field)
    {
        return TryGetPlayValue(field, out var value) ? value : null;
    }

    // 値が null でも、届いていれば真。外れた参照を、データの値で隠さないため。
    internal bool TryGetPlayValue(string field, out JsonNode? value)
    {
        value = null;
        return _context?.PlayValues is { } store && store.TryGet(_context.Entity, TypeName, field, out value);
    }

    // どのコンポーネントの値が届いても呼ばれる。全部の欄に知らせると、打ちかけの文字が消える。
    private void OnPlayValuesChanged()
    {
        UpdateUnusedScaler();
        var changed = false;
        foreach (var field in Fields)
        {
            changed |= field.NotifyIfChanged();
        }
        if (changed)
        {
            // 条件で出す行と、ヘッダのチェックを合わせる。
            Refresh();
            OnPropertyChanged(nameof(IsEnabled));
        }
    }

    private void OnSceneChanged(object? sender, SceneChangedEventArgs e)
    {
        var context = _context!;
        UpdateUnusedScaler();
        UpdateMeshColliderNotice();
        if (!e.Changes.OfType<FieldsChanged>().Any(change => change.Id == context.Entity && change.TypeName == TypeName))
        {
            return;
        }
        NotifyDataReplaced();
        OnPropertyChanged(nameof(IsEnabled));
    }

    private bool IsUnusedScaler()
    {
        // 値が届いているあいだは、実行中の木で決める。
        return TypeName == CanvasScalerType && _context is { } context
            && UiParentSize.IsWorldSpaceRoot(context.PlayValues?.FindScene(context.Entity) ?? context.Scene, context.Entity);
    }

    // 使われるかは、自分の Canvas の Render Mode、自分と祖先の Canvas の増減、親の付け替えで変わる。
    // きっかけを並べると落とすので、変更の種類を見ずに求め直す。
    // 結果が同じなら知らせない。値も知らせない（入力の途中の文字を消さないため）。
    private void UpdateUnusedScaler()
    {
        var isUnused = IsUnusedScaler();
        if (isUnused == _isUnusedScaler)
        {
            return;
        }
        _isUnusedScaler = isUnused;
        OnPropertyChanged(nameof(Notice));
        foreach (var row in _rowsByName.Values)
        {
            row.NotifyIsEnabledChanged();
        }
    }

    private string FindMeshColliderNotice()
    {
        return TypeName == MeshColliderNotice.TypeName && _context is { } context ? MeshColliderNotice.Find(context.Scene, context.Entity) : "";
    }

    // 文は、自分の値、自分と祖先の Rigidbody の増減と値、親の付け替えで変わる。変更の種類を見ずに求め直す。
    private void UpdateMeshColliderNotice()
    {
        var notice = FindMeshColliderNotice();
        if (notice == _meshColliderNotice)
        {
            return;
        }
        _meshColliderNotice = notice;
        OnPropertyChanged(nameof(Notice));
    }

    // 条件が比べるのは値そのもの。Volume のフィールドは、override ではなく value を比べる。
    private JsonNode? GetConditionValue(string name)
    {
        return _fieldsByName.TryGetValue(name, out var row) ? row.Value : _data.Get(name);
    }
}

public static class InspectorViewModelBuilder
{
    /// <summary>型情報とコンポーネントの値から、フィールドの行の ViewModel を作る。</summary>
    /// <exception cref="KeyNotFoundException">型情報に無いコンポーネントのとき。</exception>
    public static ComponentInspectorViewModel Build(SchemaDocument schema, ComponentData data)
    {
        var component = schema.FindComponent(data.TypeName)
            ?? throw new KeyNotFoundException($"型情報に無いコンポーネント: {data.TypeName}");
        return new ComponentInspectorViewModel(component, data, null, schema);
    }

    /// <summary>
    /// ヘッダの操作（有効チェック、Reset、Remove、ヘルプ）を、<paramref name="context"/> の Undo の履歴とブラウザにつなぐ。
    /// <paramref name="data"/> は、<paramref name="context"/> のシーンの中のコンポーネントそのもの。
    /// 作った ViewModel は、使い終わったら Dispose する（シーンの変更の通知の購読を外す）。
    /// </summary>
    /// <exception cref="KeyNotFoundException">型情報に無いコンポーネントのとき。</exception>
    public static ComponentInspectorViewModel Build(SchemaDocument schema, ComponentData data, ComponentEditContext context)
    {
        var component = schema.FindComponent(data.TypeName)
            ?? throw new KeyNotFoundException($"型情報に無いコンポーネント: {data.TypeName}");
        return new ComponentInspectorViewModel(component, data, context, schema);
    }

    public static ComponentInspectorViewModel Build(ComponentSchema component, ComponentData data)
    {
        return new ComponentInspectorViewModel(component, data);
    }
}

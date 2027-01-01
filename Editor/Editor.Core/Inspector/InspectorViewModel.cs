using SDEngine.Editor.Core.Inspector.Animator;
using SDEngine.Editor.Core.Inspector.Audio;
using SDEngine.Editor.Core.Project;
using System.Numerics;
using CommunityToolkit.Mvvm.ComponentModel;
using SDEngine.Editor.Core.Assets;
using SDEngine.Editor.Core.Data;
using SDEngine.Editor.Core.Inspector.EditorBuildSettings;
using SDEngine.Editor.Core.Inspector.Material;
using SDEngine.Editor.Core.Inspector.InputManager;
using SDEngine.Editor.Core.Inspector.PhysicsManager;
using SDEngine.Editor.Core.Inspector.PhysicsMaterial;
using SDEngine.Editor.Core.Inspector.ProjectSettings;
using SDEngine.Editor.Core.Inspector.RenderPipeline;
using SDEngine.Editor.Core.Inspector.Volume;
using SDEngine.Editor.Core.Platform;
using SDEngine.Editor.Core.Prefab;
using SDEngine.Editor.Core.Schema;
using SDEngine.Editor.Core.Selection;
using SDEngine.Editor.Core.Undo;

namespace SDEngine.Editor.Core.Inspector;

/// <summary>
/// Inspector パネルの ViewModel。選択を見て中身を切り替える。
/// 1 つ選んでいるとき: <see cref="Header"/> とコンポーネントの一覧。2 つ以上: 文だけ。0 個: 何も出さない。
/// </summary>
public sealed class InspectorViewModel : ObservableObject, IDisposable
{
    private static readonly IReadOnlyList<ComponentInspectorViewModel> NoComponents = [];

    /// <summary>Prefab Mode。Prefab の行の Open と、Prefab のアセットの Open Prefab が使う。null のときは、どちらも押せない。</summary>
    public PrefabStage? PrefabStage { get; set; }

    private readonly SceneDocument _scene;
    private readonly SelectionService _selection;
    private readonly UndoStack _undo;
    private readonly SchemaDocument _schema;
    private readonly IExternalBrowser? _browser;
    private readonly VolumeProfileStore? _profiles;
    private readonly AssetReferenceCatalog? _assets;
    private readonly MaterialStore? _materials;
    private readonly AssetSelectionService? _assetSelection;
    private readonly Func<string, string?>? _prefabPathOfGuid;
    private PrefabHeaderViewModel? _prefabHeader;
    private readonly PrefabApplyRevert? _prefabs;
    private EntityId? _prefabHeaderEntity;
    private MaterialInspectorViewModelBase? _material;
    // _material を作ったときのシェーダ。Material のシェーダがこれと違ったら、Inspector を作り直す。
    private string? _materialShaderGuid;
    private AssetInfoInspectorViewModel? _assetInfo;
    private EntityId? _targetId;
    private bool _isMultiSelection;
    private string? _multiSelectionMessage;
    private object? _assetView;
    private readonly Func<string, RenderPipelineAssetDocument?>? _pipelineOpener;
    private readonly Func<string, InputManagerAssetDocument?>? _inputManagerOpener;
    private readonly Func<string, PhysicsManagerAssetDocument?>? _physicsManagerOpener;
    private readonly Func<string, PhysicsMaterialDocument?>? _physicsMaterialOpener;
    private readonly Func<string, EditorBuildSettingsDocument?>? _editorBuildSettingsOpener;
    private readonly Func<string, int, MToonMaterialInspectorViewModel?>? _mtoonOpener;
    private readonly PlayValueStore? _playValues;
    private readonly PlayEntityStore? _playEntity;
    // 選んだものが再生中だけのエンティティのとき、実行中の木と、選ぶたびに作る Undo の履歴。ほかは null。
    private SceneDocument? _playOnlyScene;
    private UndoStack? _playOnlyUndo;
    private readonly LayerNames? _layerNames;
    private EntityHeaderViewModel? _header;
    private readonly Func<Vector2>? _uiScreenSize;
    private readonly UiDrivenRectStore? _uiDrivenRects;
    private IReadOnlyList<ComponentInspectorViewModel> _components = NoComponents;
    private readonly Func<string, AudioClipInspectorViewModel?>? _audioClipOpener;
    private readonly Func<string, ProjectSettingsInspectorViewModel?>? _projectSettingsOpener;

    /// <param name="schema">コンポーネントの一覧を <see cref="InspectorViewModelBuilder"/> で作るための型情報。</param>
    /// <param name="browser">コンポーネントのヘルプ（?）を開くブラウザ。null のときはヘルプを無効にする。</param>
    /// <param name="profiles">開いている Volume Profile の置き場。null のときは、Volume は型情報からの自動表示になる。</param>
    /// <param name="assets">アセット参照の欄が名前と選択リストを引く窓口。null のときは、名前を引けず、選択リストは None だけになる。</param>
    /// <param name="uiScreenSize">UI を置く画面の大きさ（px）を答える。Rect Transform の編集が使う。null のときは、既定の大きさ。</param>
    /// <param name="prefabPathOfGuid">Prefab の GUID（32 桁）からプロジェクトのパスを引く。null のときは、Prefab の行の Select を押せない。</param>
    /// <param name="audioClipOpener">音のアセットのパスから、その Inspector を作る。null か、null を返したときは、音の Inspector を出さない。</param>
    /// <param name="projectSettingsOpener">会社名と製品名の設定のパスから、その Inspector を作る。null か、null を返したときは、出さない。</param>
    /// <param name="layerNames">Layer の一覧。null のときは、組み込みの 5 つだけになる。</param>
    /// <param name="uiDrivenRects">並べる部品が決めた Rect Transform の値。null のときは、止めた欄に保存した値を出す。</param>
    /// <param name="playEntity">再生中に選んだエンティティの値。null のときは、再生中だけあるエンティティの欄を出さない。</param>
    public InspectorViewModel(
        SceneDocument scene, SelectionService selection, UndoStack undo, SchemaDocument schema, IExternalBrowser? browser = null,
        VolumeProfileStore? profiles = null, AssetReferenceCatalog? assets = null, MaterialStore? materials = null,
        AssetSelectionService? assetSelection = null, Func<string, RenderPipelineAssetDocument?>? pipelineOpener = null,
        Func<string, int, MToonMaterialInspectorViewModel?>? mtoonOpener = null,
        PlayValueStore? playValues = null, Func<string, string?>? prefabPathOfGuid = null,
        PrefabApplyRevert? prefabs = null, Func<string, InputManagerAssetDocument?>? inputManagerOpener = null,
        Func<Vector2>? uiScreenSize = null,
        Func<string, PhysicsManagerAssetDocument?>? physicsManagerOpener = null,
        Func<string, PhysicsMaterialDocument?>? physicsMaterialOpener = null, LayerNames? layerNames = null,
        Func<string, EditorBuildSettingsDocument?>? editorBuildSettingsOpener = null,
        Func<string, AudioClipInspectorViewModel?>? audioClipOpener = null, UiDrivenRectStore? uiDrivenRects = null,
        Func<string, ProjectSettingsInspectorViewModel?>? projectSettingsOpener = null, PlayEntityStore? playEntity = null)
    {
        _playEntity = playEntity;
        if (_playEntity is not null)
        {
            // 値だけの変化では作り直さない。入力中の欄を壊さないため。
            _playEntity.TargetChanged += Rebuild;
        }
        _audioClipOpener = audioClipOpener;
        _uiDrivenRects = uiDrivenRects;
        _projectSettingsOpener = projectSettingsOpener;
        _uiScreenSize = uiScreenSize;
        _inputManagerOpener = inputManagerOpener;
        _physicsManagerOpener = physicsManagerOpener;
        _physicsMaterialOpener = physicsMaterialOpener;
        _editorBuildSettingsOpener = editorBuildSettingsOpener;
        _layerNames = layerNames;
        if (_layerNames is not null)
        {
            // 欄は選択のたびに作り直すので、欄ごとに購読させず、ここで受けて作り直す。
            _layerNames.Changed += OnLayerNamesChanged;
        }
        _prefabPathOfGuid = prefabPathOfGuid;
        _prefabs = prefabs;
        if (_prefabs is not null)
        {
            // Apply と Revert は、値が変わらなくても上書きの記録を変える（太字と一覧を作り直す）。
            _prefabs.Changed += Rebuild;
        }
        _mtoonOpener = mtoonOpener;
        _pipelineOpener = pipelineOpener;
        _playValues = playValues;
        _browser = browser;
        _profiles = profiles;
        _assets = assets;
        _materials = materials;
        _assetSelection = assetSelection;
        _scene = scene;
        _selection = selection;
        _undo = undo;
        _schema = schema;
        _selection.Changed += OnSelectionChanged;
        _scene.Changed += OnSceneChanged;
        if (_assetSelection is not null)
        {
            _assetSelection.Changed += OnAssetSelectionChanged;
        }
        Rebuild();
        RebuildMaterial();
        RebuildPipelineAsset();
        RebuildInputManager();
        RebuildPhysicsManager();
        RebuildEditorBuildSettings();
        RebuildProjectSettings();
        RebuildPhysicsMaterial();
    }

    /// <summary>
    /// 選んでいる Material（<c>.mat</c>）の Inspector。Project で選んだとき、<c>--select-asset</c> で選んだときに出る。
    /// 選んでいなければ null。エンティティを選ぶと、アセットの選択は外れる。
    /// </summary>
    public MaterialInspectorViewModelBase? Material
    {
        get => _material;
        private set => SetProperty(ref _material, value);
    }

    /// <summary>
    /// 選んでいる Scene か Volume Profile のアセットの Inspector。選んでいなければ null。
    /// </summary>
    public AssetInfoInspectorViewModel? AssetInfo
    {
        get => _assetInfo;
        private set => SetProperty(ref _assetInfo, value);
    }

    /// <summary>Material の Inspector を出しているか（画面が、エンティティの欄と切り替える）。</summary>
    public bool HasMaterial => _material is not null;

    /// <summary>1 つ選んでいるときのエンティティ。それ以外は null。</summary>
    public EntityId? TargetId
    {
        get => _targetId;
        private set
        {
            if (SetProperty(ref _targetId, value))
            {
                OnPropertyChanged(nameof(CanAddComponent));
            }
        }
    }

    public bool IsMultiSelection
    {
        get => _isMultiSelection;
        private set => SetProperty(ref _isMultiSelection, value);
    }

    /// <summary>「N 個のオブジェクトを選択中。複数の同時編集には対応しない」。2 つ以上選んでいるときだけ。</summary>
    public string? MultiSelectionMessage
    {
        get => _multiSelectionMessage;
        private set => SetProperty(ref _multiSelectionMessage, value);
    }

    public EntityHeaderViewModel? Header
    {
        get => _header;
        private set => SetProperty(ref _header, value);
    }

    /// <summary>ヘッダの下の Prefab の行。インスタンス（根か中）を 1 つ選んでいるときだけ入る。</summary>
    public PrefabHeaderViewModel? PrefabHeader
    {
        get => _prefabHeader;
        private set => SetProperty(ref _prefabHeader, value);
    }

    /// <summary>EntityInfo 以外のコンポーネント（型情報にあるもの）。コンポーネントの欄の画面が使う。</summary>
    public IReadOnlyList<ComponentInspectorViewModel> Components
    {
        get => _components;
        private set
        {
            if (SetProperty(ref _components, value))
            {
                OnPropertyChanged(nameof(Transform));
                OnPropertyChanged(nameof(Volume));
            }
        }
    }

    /// <summary>選んでいるエンティティの Volume の手書きの Inspector。無ければ（Volume を持たない、Profile の置き場が無い）null。</summary>
    public VolumeEditorViewModel? Volume =>
        _components.Select(component => component.CustomEditor).OfType<VolumeEditorViewModel>().FirstOrDefault();

    /// <summary>選んでいるエンティティの Transform の手書きの Inspector。無ければ null。</summary>
    public TransformEditorViewModel? Transform =>
        _components.Select(component => component.CustomEditor).OfType<TransformEditorViewModel>().FirstOrDefault();

    /// <summary>
    /// Add Component のボタンを出すか（1 つ選んでいるときだけ）。
    /// 2 つ以上選んでいるときは、編集欄が出ないので、Add Component も出さない。
    /// </summary>
    public bool CanAddComponent => _targetId is not null;

    /// <summary>
    /// Add Component のポップアップの中身を、開くたびに新しく作る（検索文字は空から始まる）。
    /// 1 つ選んでいないときは null。使い終えたら Dispose する。
    /// </summary>
    public AddComponentViewModel? CreateAddComponent()
    {
        if (_targetId is not { } id)
        {
            return null;
        }
        if (_playOnlyScene is not null && _playOnlyUndo is not null)
        {
            return new AddComponentViewModel(_playOnlyScene, id, _playOnlyUndo, _schema);
        }
        return new AddComponentViewModel(_scene, id, _undo, _schema, _playEntity?.Target == id ? _playEntity.Document : null);
    }

    public void Dispose()
    {
        if (_material is not null)
        {
            _material.Document.Changed -= OnMaterialDocumentChanged;
        }
        _selection.Changed -= OnSelectionChanged;
        _scene.Changed -= OnSceneChanged;
        if (_playEntity is not null)
        {
            _playEntity.TargetChanged -= Rebuild;
        }
        if (_layerNames is not null)
        {
            _layerNames.Changed -= OnLayerNamesChanged;
        }
        if (_prefabs is not null)
        {
            _prefabs.Changed -= Rebuild;
        }
        if (_assetSelection is not null)
        {
            _assetSelection.Changed -= OnAssetSelectionChanged;
        }
        _material?.Dispose();
        _assetInfo?.Dispose();
        _header?.Dispose();
        DisposeComponents(_components);
        ShowAsset(null);
    }

    private void OnSelectionChanged(object? sender, EventArgs e)
    {
        // 入力中の名前は、確定してから切り替える（Unity と同じ）。
        _header?.CommitName();
        // エンティティを選んだら、アセットの選択は外す（Material の Inspector を閉じる）。
        if (_selection.Selected.Count > 0)
        {
            _assetSelection?.Clear();
        }
        Rebuild();
        if (_selection.Selected.Count > 0)
        {
            ShowAsset(null);
        }
    }

    /// <summary>
    /// シーンのオブジェクトを選んでいないときに、アセットの Inspector（Render Pipeline Asset など）を出す。
    /// null で消す。オブジェクトを選ぶと消える。入れ替えたとき、前のものが IDisposable なら Dispose する。
    /// </summary>
    public void ShowAsset(object? view)
    {
        var old = _assetView;
        if (ReferenceEquals(old, view))
        {
            return;
        }
        AssetView = view;
        (old as IDisposable)?.Dispose();
    }

    /// <summary>Animator のパネルで選んだものの Inspector を出す。エンティティとアセットの選択は外す。null で消す。</summary>
    public void ShowAnimatorSelection(AnimatorGraphInspectorViewModel? view)
    {
        if (view is not null)
        {
            _selection.Clear();
            _assetSelection?.Clear();
            ShowAsset(view);
        }
        else if (_assetView is AnimatorGraphInspectorViewModel)
        {
            ShowAsset(null);
        }
    }

    /// <summary>表示中のアセットの Inspector の ViewModel。無ければ null。</summary>
    public object? AssetView
    {
        get => _assetView;
        private set => SetProperty(ref _assetView, value);
    }

    /// <summary>アセットが消えたあとなどに、中身を作り直す（参照の欄の名前を引き直す）。選択は変えない。</summary>
    public void Refresh()
    {
        Rebuild();
        RebuildMaterial();
        RebuildPipelineAsset();
        RebuildInputManager();
        RebuildPhysicsManager();
        RebuildEditorBuildSettings();
        RebuildProjectSettings();
        RebuildPhysicsMaterial();
        RebuildMToon();
        // アセットから作り直すものではないので、Motion の名前だけを引き直す。
        (_assetView as AnimatorGraphInspectorViewModel)?.Reload();
    }

    private void OnAssetSelectionChanged(object? sender, EventArgs e)
    {
        // アセットを選んだら、エンティティの選択は外す。
        if (_assetSelection?.Path is not null)
        {
            _selection.Clear();
            ShowAnimatorSelection(null);
        }
        RebuildMaterial();
        RebuildPipelineAsset();
        RebuildInputManager();
        RebuildPhysicsManager();
        RebuildEditorBuildSettings();
        RebuildProjectSettings();
        RebuildPhysicsMaterial();
        RebuildMToon();
    }

    // VRM のマテリアルのサブアセットを選んだとき、MToon の Inspector を出す。
    private void RebuildMToon()
    {
        if (_assetSelection is { Path: { } path, MaterialIndex: { } index } && _mtoonOpener?.Invoke(path, index) is { } view)
        {
            ShowAsset(view);
        }
        else if (_assetView is MToonMaterialInspectorViewModel)
        {
            ShowAsset(null);
        }
    }

    private void RebuildPipelineAsset()
    {
        if (_assetSelection?.Path is { } path && _pipelineOpener is not null
            && path.EndsWith(".renderpipeline", StringComparison.OrdinalIgnoreCase) && _pipelineOpener(path) is { } document)
        {
            ShowAsset(new RenderPipelineAssetInspectorViewModel(document, _undo, _assets));
        }
        else if (_assetView is RenderPipelineAssetInspectorViewModel)
        {
            ShowAsset(null);
        }
    }

    // 入力と物理の設定、書き出すシーンの一覧、会社名と製品名の設定は .asset なので、拡張子では決めず、開く側（ファイルの中身を見る）に任せる。
    private void RebuildInputManager()
    {
        if (_assetSelection?.Path is { } path && _inputManagerOpener is not null
            && path.EndsWith(".asset", StringComparison.OrdinalIgnoreCase) && _inputManagerOpener(path) is { } document)
        {
            ShowAsset(new InputManagerInspectorViewModel(document, _undo));
        }
        else if (_assetView is InputManagerInspectorViewModel)
        {
            ShowAsset(null);
        }
    }

    private void RebuildPhysicsManager()
    {
        if (_assetSelection?.Path is { } path && _physicsManagerOpener is not null
            && path.EndsWith(".asset", StringComparison.OrdinalIgnoreCase) && _physicsManagerOpener(path) is { } document)
        {
            ShowAsset(new PhysicsManagerInspectorViewModel(document, _undo));
        }
        else if (_assetView is PhysicsManagerInspectorViewModel)
        {
            ShowAsset(null);
        }
    }

    private void RebuildEditorBuildSettings()
    {
        if (_assetSelection?.Path is { } path && _editorBuildSettingsOpener is not null
            && path.EndsWith(".asset", StringComparison.OrdinalIgnoreCase) && _editorBuildSettingsOpener(path) is { } document)
        {
            ShowAsset(new EditorBuildSettingsInspectorViewModel(document, _undo, _assets));
        }
        else if (_assetView is EditorBuildSettingsInspectorViewModel)
        {
            ShowAsset(null);
        }
    }

    private void RebuildProjectSettings()
    {
        if (_assetSelection?.Path is { } path && path.EndsWith(".asset", StringComparison.OrdinalIgnoreCase)
            && _projectSettingsOpener?.Invoke(path) is { } view)
        {
            ShowAsset(view);
        }
        else if (_assetView is ProjectSettingsInspectorViewModel)
        {
            ShowAsset(null);
        }
    }

    private void RebuildPhysicsMaterial()
    {
        if (_assetSelection?.Path is { } path && _physicsMaterialOpener is not null
            && path.EndsWith(".physicMaterial", StringComparison.OrdinalIgnoreCase) && _physicsMaterialOpener(path) is { } document)
        {
            ShowAsset(new PhysicsMaterialInspectorViewModel(document, _undo));
        }
        else if (_assetView is PhysicsMaterialInspectorViewModel)
        {
            ShowAsset(null);
        }
    }

    private void RebuildMaterial()
    {
        var old = _material;
        if (old is not null)
        {
            old.Document.Changed -= OnMaterialDocumentChanged;
        }
        MaterialInspectorViewModelBase? created = null;
        if (_assetSelection?.Path is { } path && _materials is not null && path.EndsWith(".mat", StringComparison.OrdinalIgnoreCase))
        {
            try
            {
                created = MaterialInspectorRegistry.Create(_materials.Open(path), _undo, _assets);
            }
            catch (MaterialException exception)
            {
                System.Diagnostics.Trace.TraceWarning($"Material を開けない: {exception.Message}");
            }
        }
        _materialShaderGuid = created?.Document.ShaderGuid;
        if (created is not null)
        {
            created.Document.Changed += OnMaterialDocumentChanged;
        }
        Material = created;
        OnPropertyChanged(nameof(HasMaterial));
        old?.Dispose();
        RebuildAssetInfo();
    }

    // シェーダの切り替え（Shader の行、その Undo と Redo）で、行の並びが変わる。
    private void OnMaterialDocumentChanged(object? sender, EventArgs e)
    {
        if (_material is not null && _material.Document.ShaderGuid != _materialShaderGuid)
        {
            RebuildMaterial();
        }
    }

    private void RebuildAssetInfo()
    {
        var old = _assetInfo;
        AssetInfoInspectorViewModel? created = null;
        if (_assetSelection?.Path is { } path)
        {
            if (path.EndsWith(".scene", StringComparison.OrdinalIgnoreCase))
            {
                created = new SceneAssetInspectorViewModel(path);
            }
            else if (PrefabInstantiator.IsPrefabPath(path))
            {
                created = new PrefabAssetInspectorViewModel(path, PrefabStage is { } stage ? () => stage.Open(path) : null);
            }
            else if (path.EndsWith(".volumeprofile", StringComparison.OrdinalIgnoreCase) && _profiles?.Find(path) is { } profile)
            {
                created = new VolumeProfileAssetInspectorViewModel(path, profile, _undo, _schema, _browser, _assets);
            }
            else if (AssetTypeResolver.Resolve(path) == AssetTypeResolver.AudioClip)
            {
                created = _audioClipOpener?.Invoke(path);
            }
        }
        AssetInfo = created;
        old?.Dispose();
    }

    private void OnSceneChanged(object? sender, SceneChangedEventArgs e)
    {
        // 対象が消えた、全体が入れ替わった、コンポーネントが増減した。値の変更は、ヘッダが自分で追う。
        var target = TargetId;
        if (e.Changes.Any(change => change is DocumentReplaced or EntityDestroyed
                or ComponentAdded or ComponentRemoved or PrefabLinkChanged && IsAbout(change, target)))
        {
            Rebuild();
        }
    }

    private static bool IsAbout(SceneChange change, EntityId? target)
    {
        return change switch
        {
            ComponentAdded added => added.Id == target,
            ComponentRemoved removed => removed.Id == target,
            _ => true,
        };
    }

    private void OnLayerNamesChanged(object? sender, EventArgs e)
    {
        Rebuild();
    }

    private void Rebuild()
    {
        var oldHeader = _header;
        var oldComponents = _components;
        var ids = _selection.Selected;
        var single = ids.Count == 1 && _scene.Find(ids[0]) is { } entity && entity.FindComponent(EntityInfoView.TypeName) is not null
            ? entity
            : null;
        // 編集中のシーンに無くても、値が届いていれば、実行中の木から出す。書き込みは、実行中の木と使い捨ての履歴に行う。
        _playOnlyScene = null;
        _playOnlyUndo = null;
        if (single is null && ids.Count == 1 && !_scene.Contains(ids[0]) && _playEntity is { } playEntity && playEntity.Target == ids[0]
            && playEntity.Document.Find(ids[0]) is { } running && running.FindComponent(EntityInfoView.TypeName) is not null)
        {
            single = running;
            _playOnlyScene = playEntity.Document;
            _playOnlyUndo = new UndoStack();
        }

        TargetId = single?.Id;
        IsMultiSelection = ids.Count >= 2;
        MultiSelectionMessage = ids.Count >= 2 ? $"{ids.Count} 個のオブジェクトを選択中。複数の同時編集には対応しない" : null;
        Header = single is null ? null : new EntityHeaderViewModel(
            _playOnlyScene ?? _scene, single.Id, _playOnlyUndo ?? _undo, _layerNames, _playOnlyScene is null ? _playValues : null);
        if (single?.PrefabLink is not { } link || _playOnlyScene is not null)
        {
            PrefabHeader = null;
        }
        else if (PrefabHeader is not null && _prefabHeaderEntity == single.Id)
        {
            // 同じインスタンスなら作り直さない（開いている上書きの一覧を閉じない）。
            PrefabHeader.Refresh();
        }
        else
        {
            var id = single.Id;
            _prefabHeaderEntity = id;
            var sourcePrefab = link.Instance.SourcePrefab;
            PrefabHeader = new PrefabHeaderViewModel(
                sourcePrefab, _prefabPathOfGuid, _assetSelection,
                _prefabs is { } prefabs ? () => new OverridesListViewModel(_scene, id, prefabs, _schema) : null,
                PrefabStage is { } stage ? () => stage.OpenGuid(sourcePrefab) : null);
        }
        Components = single is null ? NoComponents : BuildComponents(single);
        oldHeader?.Dispose();
        DisposeComponents(oldComponents);
    }

    private static void DisposeComponents(IReadOnlyList<ComponentInspectorViewModel> components)
    {
        foreach (var component in components)
        {
            component.Dispose();
        }
    }

    private void OpenVrmMaterial(string path, int index)
    {
        _assetSelection?.SelectMaterial(path, index);
    }

    /// <summary>アセット参照の欄から開く。アセットの選択を替える（エンティティの選択は外れ、Project で選んだときと同じ Inspector が出る）。</summary>
    private void OpenAsset(string path)
    {
        _assetSelection?.Select(path);
    }

    private IReadOnlyList<ComponentInspectorViewModel> BuildComponents(EntityData entity)
    {
        var id = entity.Id;
        Func<string, IDisposable>? hold = _playEntity is { } playEntity ? typeName => playEntity.HoldValues(id, typeName) : null;
        var context = new ComponentEditContext(
            _scene, id, _undo, _browser, _schema, _profiles, _assets, OpenAsset, OpenVrmMaterial, _playValues, _prefabs,
            _uiScreenSize, _layerNames, _uiDrivenRects, hold);
        // 値が届いているエンティティは、実行中にあるコンポーネントを出す。編集中のシーンに無い型は、実行中の木に書く。
        var running = _playEntity is not null && _playEntity.Target == id ? _playEntity.Document.Find(id) : null;
        if (running is null)
        {
            return
            [
                .. entity.Components
                    .Where(component => component.TypeName != EntityInfoView.TypeName && _schema.FindComponent(component.TypeName) is not null)
                    .Select(component => InspectorViewModelBuilder.Build(_schema, component, context)),
            ];
        }
        // Volume Profile はアセットなので、使い捨ての履歴で書き換えさせない。Profiles を渡さなければ、型情報からの表示になる。
        var playContext = new ComponentEditContext(
            _playEntity!.Document, id, _playOnlyUndo ?? new UndoStack(), _browser, _schema, null, _assets, OpenAsset, OpenVrmMaterial,
            null, null, _uiScreenSize, _layerNames, _uiDrivenRects, hold, IsPlayEntity: true);
        return
        [
            .. running.Components
                .Where(component => component.TypeName != EntityInfoView.TypeName && _schema.FindComponent(component.TypeName) is not null)
                .Select(component => _playOnlyScene is null && entity.FindComponent(component.TypeName) is { } edited
                    ? InspectorViewModelBuilder.Build(_schema, edited, context)
                    : InspectorViewModelBuilder.Build(_schema, component, playContext)),
        ];
    }
}

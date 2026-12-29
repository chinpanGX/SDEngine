using System.Windows.Input;
using SDEngine.Editor.Core.Data;
using SDEngine.Editor.Core.Placement;
using SDEngine.Editor.Core.Prefab;
using SDEngine.Editor.Core.Schema;
using SDEngine.Editor.Core.Selection;
using SDEngine.Editor.Core.Shell;
using SDEngine.Editor.Core.Undo;

namespace SDEngine.Editor.Core.Hierarchy;

/// <summary>
/// Hierarchy の作成メニューの項目とコマンド。右クリックのメニューと GameObject メニューが同じ <see cref="Items"/> を使う。
/// 各項目のコマンドの引数は、親にするエンティティ（<see cref="EntityId"/>）。null（引数なし）は最上位に作る。
/// Hierarchy でエンティティを右クリックして作るときは、画面がそのエンティティを渡す。作ったエンティティは選ぶ（Unity と同じ）。
/// 1 回の作成が 1 回の Undo（<see cref="EntityCreator"/>）。位置は <see cref="PlacementService"/> が決める: Scene View の注視点（停止中は最後に受け取った値、無ければ原点）。
/// 位置決めを渡さないときは原点。
/// </summary>
public sealed class CreateMenuViewModel
{
    private readonly SceneDocument _document;
    private readonly SelectionService _selection;
    private readonly UndoStack _undo;
    private readonly SchemaDocument _schema;
    private readonly PlacementService? _placement;

    public CreateMenuViewModel(SceneDocument document, SelectionService selection, UndoStack undo, SchemaDocument schema, PlacementService? placement = null)
    {
        ArgumentNullException.ThrowIfNull(document);
        ArgumentNullException.ThrowIfNull(selection);
        ArgumentNullException.ThrowIfNull(undo);
        ArgumentNullException.ThrowIfNull(schema);
        _document = document;
        _selection = selection;
        _undo = undo;
        _schema = schema;
        _placement = placement;
        Items =
        [
            Leaf("Create Empty", "CreateEmpty"),
            Group("3D Object", "Cube", "Sphere", "Plane"),
            Group("Light", "DirectionalLight", "PointLight", "SpotLight"),
            Leaf("Camera", "Camera"),
            Group("Volume", "GlobalVolume", "BoxVolume", "SphereVolume"),
            Group("UI", "Canvas", "Image", "Text", "Button", "Toggle", "Slider", "Scrollbar", "ScrollView", "InputField"),
            Group("Audio", "AudioSource"),
            Group("Visual Effects", "ParticleSystem"),
        ];
    }

    /// <summary>メニューの項目（最上位は Create Empty、3D Object、Light、Camera、Volume、UI、Audio、Visual Effects）。葉のコマンドの引数が親（null は最上位。UI は <see cref="EntityCreator"/> が決める）。</summary>
    public IReadOnlyList<MenuItemViewModel> Items { get; }

    /// <summary>Prefab Mode。開いている間は、親の決まらない Canvas を Prefab の根の子に作る。</summary>
    public PrefabStage? PrefabStage { get; set; }

    /// <summary>エンティティを作って選ぶ。親が無い（シーンに無い）ときは最上位に作る。UI の項目の親は <see cref="EntityCreator"/> が決める。1 回の Undo。</summary>
    /// <returns>作ったエンティティの ID。</returns>
    public EntityId Create(EntityTemplate template, EntityId? parent)
    {
        ArgumentNullException.ThrowIfNull(template);
        var (id, command) = EntityCreator.Build(
            _document, _schema, template, parent, _selection.Primary,
            position: _placement is null || template.IsUi ? null : target => _placement.LocalPosition(_document, target),
            prefabRoot: PrefabStage is { IsOpen: true } && _document.Roots.Count > 0 ? _document.Roots[0] : null);
        _undo.Execute(command);
        _selection.Set([id], id);
        return id;
    }

    // 見出しは、作るエンティティの名前をそのまま使う（Create Empty だけ別）。
    private MenuItemViewModel Leaf(string header, string key)
    {
        return new MenuItemViewModel(header, new CreateCommand(this, EntityTemplates.Get(key)));
    }

    private MenuItemViewModel Group(string header, params string[] keys)
    {
        return new MenuItemViewModel(header, children: [.. keys.Select(key => Leaf(EntityTemplates.Get(key).Name, key))]);
    }

    private sealed class CreateCommand(CreateMenuViewModel owner, EntityTemplate template) : ICommand
    {
#pragma warning disable CS0067 // 常に実行できるので、発火しない
        public event EventHandler? CanExecuteChanged;
#pragma warning restore CS0067

        public bool CanExecute(object? parameter)
        {
            return true;
        }

        public void Execute(object? parameter)
        {
            owner.Create(template, parameter is EntityId parent ? parent : null);
        }
    }
}

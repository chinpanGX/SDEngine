using System.Windows.Input;
using SDEngine.Editor.Core.Data;
using SDEngine.Editor.Core.Placement;
using SDEngine.Editor.Core.Schema;
using SDEngine.Editor.Core.Selection;
using SDEngine.Editor.Core.Shell;
using SDEngine.Editor.Core.Undo;

namespace SDEngine.Editor.Core.Hierarchy;

/// <summary>
/// Hierarchy の作成メニュー（FR-HIE-03）の項目とコマンド。右クリックのメニューと GameObject メニューが同じ <see cref="Items"/> を使う。
/// 各項目のコマンドの引数は、親にするエンティティ（<see cref="EntityId"/>）。null（引数なし）は最上位に作る。
/// Hierarchy でエンティティを右クリックして作るときは、画面がそのエンティティを渡す。作ったエンティティは選ぶ（Unity と同じ）。
/// 1 回の作成が 1 回の Undo（<see cref="CreateEntityCommand"/>）。位置は <see cref="PlacementService"/>（FR-PLC-01）が決める: Scene View の注視点（停止中は最後に受け取った値、無ければ原点）。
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
        ];
    }

    /// <summary>メニューの項目（最上位は Create Empty、3D Object、Light、Camera、Volume）。葉のコマンドの引数が親（null は最上位）。</summary>
    public IReadOnlyList<MenuItemViewModel> Items { get; }

    /// <summary>エンティティを作って選ぶ。親が無い（シーンに無い）ときは最上位に作る。1 回の Undo。</summary>
    /// <returns>作ったエンティティの ID。</returns>
    public EntityId Create(EntityTemplate template, EntityId? parent)
    {
        ArgumentNullException.ThrowIfNull(template);
        var id = EntityId.NewId();
        var validParent = parent is { } candidate && _document.Contains(candidate) ? parent : null;
        var components = template.Build(_schema);
        if (_placement is not null && components.FirstOrDefault(component => component.TypeName == TransformView.TypeName) is { } transform)
        {
            new TransformView(transform).LocalPosition = _placement.LocalPosition(_document, validParent);
        }
        _undo.Execute(new CreateEntityCommand(_document, id, validParent, template.Name, components));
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

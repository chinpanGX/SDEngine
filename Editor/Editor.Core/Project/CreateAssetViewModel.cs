using CommunityToolkit.Mvvm.Input;
using SDEngine.Editor.Core.Assets;
using SDEngine.Editor.Core.Selection;

namespace SDEngine.Editor.Core.Project;

/// <summary>Create のメニューの 1 項目。</summary>
/// <param name="Kind">作る種類。</param>
/// <param name="Header">メニューの文字（Unity と同じ。Scene、Volume Profile、Material）。</param>
/// <param name="Group">入れ子にする親のメニューの文字（Script など）。null なら Create の直下。</param>
public sealed record CreateAssetItem(AssetKind Kind, string Header, string? Group = null);

/// <summary>
/// Project の右クリック > Create と <c>+ Create</c>。作る先は、Project で今開いているフォルダ。
/// 作ったら、そのアセットを選び（<see cref="AssetSelectionService"/>。Inspector に出る）、名前を編集できる状態にする（<c>BeginRename</c>）。
/// スクリプト（Component、System）は選ぶだけで、名前の編集は始めない。
/// Undo の対象にしない。ランタイムの接続には依存しない。
/// </summary>
public sealed class CreateAssetViewModel
{
    private readonly AssetFactory _factory;
    private readonly ProjectViewModel _project;
    private readonly AssetSelectionService? _selection;

    public CreateAssetViewModel(AssetFactory factory, ProjectViewModel project, AssetSelectionService? selection)
    {
        ArgumentNullException.ThrowIfNull(factory);
        ArgumentNullException.ThrowIfNull(project);
        _factory = factory;
        _project = project;
        _selection = selection;
        CreateCommand = new RelayCommand<AssetKind>(kind => Execute(kind));
    }

    /// <summary>メニューの項目（並びの順）。メインメニューは、プロジェクトを開くより前に作るので、インスタンスが無くても読めるようにする。</summary>
    public static IReadOnlyList<CreateAssetItem> AllItems { get; } =
    [
        new(AssetKind.Scene, "Scene"),
        new(AssetKind.VolumeProfile, "Volume Profile"),
        new(AssetKind.Material, "Material"),
        new(AssetKind.ScriptComponent, "Component", "Script"),
        new(AssetKind.ScriptSystem, "System", "Script"),
        new(AssetKind.InputManager, "Input Manager"),
        new(AssetKind.PhysicsManager, "Physics Manager"),
        new(AssetKind.PhysicsMaterial, "Physics Material"),
        new(AssetKind.AnimatorController, "Animator Controller"),
        new(AssetKind.AvatarMask, "Avatar Mask"),
        new(AssetKind.AudioMixer, "Audio Mixer"),
        new(AssetKind.ProjectSettings, "Project Settings"),
        new(AssetKind.EditorBuildSettings, "Editor Build Settings"),
    ];

    /// <summary><see cref="AllItems"/> と同じ。</summary>
    public IReadOnlyList<CreateAssetItem> Items => AllItems;

    /// <summary>引数は <see cref="AssetKind"/>。</summary>
    public IRelayCommand<AssetKind> CreateCommand { get; }

    /// <summary>最後に作ったアセットの GUID（無ければ null）。</summary>
    public CreatedAsset? Last { get; private set; }

    /// <summary>テストと画面が呼ぶ。作ったアセットを返す。書けなかったときは null（Project の根が無い、書き込みの失敗）。</summary>
    public CreatedAsset? Execute(AssetKind kind)
    {
        var folder = _project.SelectedFolder?.RelativePath ?? _project.Root;
        CreatedAsset created;
        try
        {
            created = _factory.Create(kind, folder);
        }
        catch (Exception exception) when (exception is IOException or UnauthorizedAccessException)
        {
            System.Diagnostics.Trace.TraceWarning($"アセットを作れない: {exception.Message}");
            return null;
        }
        Last = created;
        if (_project.IsSearching)
        {
            _project.LeaveSearch();
        }
        _project.Refresh();
        _selection?.Select(created.Path);
        // スクリプトは、名前の編集を始めない。一覧のリネームは 1 ファイルだけを動かすので、.h と .cpp の組、
        // 中の型の名前、#include がファイルの名前とずれて、ビルドが壊れる。
        // 入力と物理の設定、書き出すシーンの一覧、会社名と製品名の設定も、Runtime が決まった名前で読むので、名前の編集を始めない。
        if (kind is not (AssetKind.ScriptComponent or AssetKind.ScriptSystem or AssetKind.InputManager or AssetKind.PhysicsManager
                or AssetKind.EditorBuildSettings or AssetKind.ProjectSettings)
            && _project.FindItem(created.Path) is { } item)
        {
            _project.BeginRename(item);
        }
        return created;
    }
}

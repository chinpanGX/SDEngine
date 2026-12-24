using System.Collections.ObjectModel;
using System.ComponentModel;
using System.Text.Json;
using CommunityToolkit.Mvvm.ComponentModel;
using CommunityToolkit.Mvvm.Input;
using SDEngine.Editor.Core.Project;
using SDEngine.Editor.Core.Schema;

namespace SDEngine.Editor.Core.Hub;

/// <summary>Hub の画面。プロジェクトの一覧、作成、Editor.exe の起動を行う。</summary>
public sealed partial class HubViewModel : ObservableObject
{
    private readonly HubOptions _options;
    private readonly string _schemaPath;
    private readonly IEditorLauncher _launcher;
    private readonly IFolderPicker _picker;
    private readonly TimeProvider _time;

    private string? _message;

    /// <param name="options">Hub.exe の引数。</param>
    /// <param name="schemaPath">新しいプロジェクトのシーンを書くための schema.json。</param>
    /// <param name="launcher">Editor.exe の起動。</param>
    /// <param name="picker">フォルダを選ぶ画面。</param>
    /// <param name="time">省略すると、PC の時計。</param>
    public HubViewModel(HubOptions options, string schemaPath, IEditorLauncher launcher, IFolderPicker picker, TimeProvider? time = null)
    {
        _options = options;
        _schemaPath = schemaPath;
        _launcher = launcher;
        _picker = picker;
        _time = time ?? TimeProvider.System;

        Show(LoadList());
    }

    /// <summary>新しい順。</summary>
    public ObservableCollection<HubProjectItem> Projects { get; } = [];

    /// <summary>直前の操作がうまくいかなかった理由。無ければ null。</summary>
    public string? Message
    {
        get => _message;
        private set => SetProperty(ref _message, value);
    }

    public string? PickFolder() => _picker.Pick();

    /// <summary>プロジェクトを作り、そのシーンを Editor.exe で開く。</summary>
    /// <returns>フォルダを作れたら true。Editor.exe を起動できなくても true で、理由は <see cref="Message"/> に入る。</returns>
    public bool Create(string location, string name)
    {
        ClearMessage();
        ProjectCreator creator;
        try
        {
            creator = new ProjectCreator(SchemaDocument.Load(_schemaPath, null));
        }
        catch (Exception exception) when (exception is IOException or UnauthorizedAccessException or JsonException or InvalidDataException)
        {
            Message = $"型情報 schema.json を読めません: {exception.Message}";
            return false;
        }

        var result = creator.Create(location, name);
        if (result is not { Succeeded: true, Root: { } root, ScenePath: { } scenePath })
        {
            Message = result.Message;
            return false;
        }
        Launch(root, ["--scene", scenePath], $"{root} を作りましたが、");
        return true;
    }

    /// <summary>全部の項目のフォルダがあるかを調べ直す。</summary>
    public void RefreshMissing()
    {
        foreach (var item in Projects)
        {
            item.RefreshMissing();
        }
        OpenCommand.NotifyCanExecuteChanged();
    }

    public void ClearMessage() => Message = null;

    private static bool CanOpen(HubProjectItem? item) => item is { IsMissing: false };

    [RelayCommand(CanExecute = nameof(CanOpen))]
    private void Open(HubProjectItem? item)
    {
        if (item is not null)
        {
            OpenRoot(item.Root);
        }
    }

    [RelayCommand]
    private void OpenFolder()
    {
        ClearMessage();
        if (_picker.Pick() is { } folder)
        {
            OpenRoot(ProjectList.Normalize(folder));
        }
    }

    private static bool CanRemove(HubProjectItem? item) => item is not null;

    [RelayCommand(CanExecute = nameof(CanRemove))]
    private void Remove(HubProjectItem? item)
    {
        if (item is not null)
        {
            ClearMessage();
            ChangeList(list => list.Remove(item.Root));
        }
    }

    private void OpenRoot(string root)
    {
        ClearMessage();
        if (!Directory.Exists(root))
        {
            RefreshMissing();
            Message = $"{root} が見つかりません";
            return;
        }
        if (!Directory.Exists(Path.Combine(root, "Assets")))
        {
            Message = $"{root} には Assets/ が無いので、プロジェクトとして開けません";
            return;
        }
        Launch(root, [], "");
    }

    // 起動できたときだけ、一覧の先頭に入れる。
    private void Launch(string root, string[] sceneArguments, string failurePrefix)
    {
        try
        {
            _launcher.Launch(["--project", root, .. sceneArguments, .. _options.EditorArguments]);
        }
        catch (Win32Exception exception)
        {
            Message = $"{failurePrefix}Editor.exe を起動できません: {exception.Message}";
            return;
        }
        ChangeList(list => list.MoveToTop(root, _time.GetUtcNow()));
    }

    // もう 1 つの Hub.exe が足した項目を消さないように、毎回ファイルを読み直してから変える。
    private void ChangeList(Action<ProjectList> change)
    {
        var list = LoadList();
        change(list);
        try
        {
            list.Save();
        }
        catch (Exception exception) when (exception is IOException or UnauthorizedAccessException)
        {
            Message = $"プロジェクトの一覧を保存できません: {exception.Message}";
        }
        Show(list);
    }

    private ProjectList LoadList()
    {
        var list = ProjectList.Load(_options.ProjectsFile);
        if (list.Warning is not null)
        {
            Message = list.Warning;
        }
        return list;
    }

    private void Show(ProjectList list)
    {
        Projects.Clear();
        foreach (var entry in list.Entries)
        {
            Projects.Add(new HubProjectItem(entry, _time.LocalTimeZone));
        }
    }
}

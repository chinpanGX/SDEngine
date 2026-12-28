using CommunityToolkit.Mvvm.ComponentModel;
using SDEngine.Editor.Core.Assets;
using SDEngine.Editor.Core.Undo;

namespace SDEngine.Editor.Core.Inspector.ProjectSettings;

/// <summary>
/// 会社名、製品名、版（<c>ProjectSettings.asset</c>）の Inspector。編集は Undo できるコマンドで行い、ファイルへは保存のときに書く。
/// 空の文字列を入れると、既定の値を書く。
/// </summary>
public sealed class ProjectSettingsInspectorViewModel : ObservableObject, IDisposable
{
    private readonly UndoStack _undo;
    private readonly string _projectRoot;

    /// <param name="projectRoot">プロジェクトのフォルダ。製品名の既定の値を、この名前から作る。</param>
    public ProjectSettingsInspectorViewModel(ProjectSettingsDocument document, UndoStack undo, string projectRoot)
    {
        Document = document;
        _undo = undo;
        _projectRoot = projectRoot;
        Document.Changed += OnDocumentChanged;
        Document.DirtyChanged += OnDirtyChanged;
    }

    public ProjectSettingsDocument Document { get; }

    /// <summary>見出しの文字（ファイル名。未保存のとき *）。</summary>
    public string Title => Document.DisplayName;

    public string Notice => "Company Name か Product Name を変えると、保存のフォルダが変わります。前のデータは読まれません。";

    public string CompanyName
    {
        get => Document.Settings.CompanyName;
        set => Set(nameof(CompanyName), "Change Company Name", CompanyName, value, Assets.ProjectSettings.Default.CompanyName,
            (settings, text) => settings with { CompanyName = text });
    }

    public string ProductName
    {
        get => Document.Settings.ResolveProductName(_projectRoot);
        set => Set(nameof(ProductName), "Change Product Name", ProductName, value, Assets.ProjectSettings.DefaultProductName(_projectRoot),
            (settings, text) => settings with { ProductName = text });
    }

    public string Version
    {
        get => Document.Settings.Version;
        set => Set(nameof(Version), "Change Version", Version, value, Assets.ProjectSettings.Default.Version,
            (settings, text) => settings with { Version = text });
    }

    private void Set(
        string property, string name, string current, string value, string fallback,
        Func<Assets.ProjectSettings, string, Assets.ProjectSettings> change)
    {
        var text = value.Length > 0 ? value : fallback;
        if (text != current)
        {
            _undo.Execute(ProjectSettingsCommands.Set(Document, name, settings => change(settings, text)));
            return;
        }
        // 空にした欄に、今の値を出し直す。
        OnPropertyChanged(property);
    }

    private void OnDocumentChanged(object? sender, EventArgs e)
    {
        OnPropertyChanged(nameof(CompanyName));
        OnPropertyChanged(nameof(ProductName));
        OnPropertyChanged(nameof(Version));
        OnPropertyChanged(nameof(Title));
    }

    private void OnDirtyChanged(object? sender, EventArgs e)
    {
        OnPropertyChanged(nameof(Title));
    }

    public void Dispose()
    {
        Document.Changed -= OnDocumentChanged;
        Document.DirtyChanged -= OnDirtyChanged;
    }
}

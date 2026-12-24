using System.Globalization;
using CommunityToolkit.Mvvm.ComponentModel;

namespace SDEngine.Editor.Core.Hub;

/// <summary>Hub の一覧の 1 行。</summary>
public sealed class HubProjectItem : ObservableObject
{
    private bool _isMissing;

    internal HubProjectItem(ProjectEntry entry, TimeZoneInfo timeZone)
    {
        Root = entry.Path;
        // ドライブの直下には、フォルダの名前が無い。
        Name = Path.GetFileName(Root) is { Length: > 0 } name ? name : Root;
        LastOpenedText = TimeZoneInfo.ConvertTime(entry.LastOpened, timeZone).ToString("yyyy-MM-dd HH:mm", CultureInfo.InvariantCulture);
        _isMissing = !Directory.Exists(Root);
    }

    public string Root { get; }

    public string Name { get; }

    public string PathText => Root.Replace('\\', '/') + (IsMissing ? "  (missing)" : "");

    public string LastOpenedText { get; }

    /// <summary>フォルダが無くなったか。<see cref="RefreshMissing"/> で調べ直す。</summary>
    public bool IsMissing
    {
        get => _isMissing;
        private set
        {
            if (SetProperty(ref _isMissing, value))
            {
                OnPropertyChanged(nameof(PathText));
            }
        }
    }

    /// <summary>行の UI Automation の名前になる。</summary>
    public override string ToString() => Name;

    internal void RefreshMissing() => IsMissing = !Directory.Exists(Root);
}

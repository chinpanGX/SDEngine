using System.Windows;
using AvalonDock;
using AvalonDock.Themes;

namespace SDEngine.Editor.Themes;

/// <summary>
/// Unity 風のダークテーマ（D-EDT-08）の読み込み。<c>App</c> と、テーマを確かめるテストが同じ関数を呼ぶ（FR-EDT-06）。
/// </summary>
public static class ThemeResources
{
    private const string ThemeFolder = "/Editor;component/Themes/";

    private static readonly Uri DarkThemeUri = new(ThemeFolder + "DarkTheme.xaml", UriKind.Relative);
    private static readonly Uri ControlStylesUri = new(ThemeFolder + "ControlStyles.xaml", UriKind.Relative);
    private static readonly Uri AvalonDockThemeUri = new(ThemeFolder + "AvalonDockTheme.xaml", UriKind.Relative);

    /// <summary>色（DarkTheme.xaml）と部品のスタイル（ControlStyles.xaml）を、<paramref name="target"/> に読み込む。</summary>
    public static void Load(ResourceDictionary target)
    {
        ArgumentNullException.ThrowIfNull(target);
        MergeOnce(target, DarkThemeUri);
        MergeOnce(target, ControlStylesUri);
    }

    /// <summary>
    /// ドッキングを VS2013 Dark のテーマにし、タブ列とパネルの色を DarkTheme.xaml の色で上書きする（Q-EDT-09）。
    /// 上書きは、その DockingManager の Resources に足す。DockingManager.Theme のほうが近くの辞書なので、アプリ全体の辞書では負ける。
    /// </summary>
    public static void ApplyTo(DockingManager manager)
    {
        ArgumentNullException.ThrowIfNull(manager);
        manager.Theme = new Vs2013DarkTheme();
        MergeOnce(manager.Resources, AvalonDockThemeUri);
    }

    private static void MergeOnce(ResourceDictionary target, Uri source)
    {
        if (target.MergedDictionaries.Any(dictionary => dictionary.Source == source))
        {
            return;
        }
        target.MergedDictionaries.Add(new ResourceDictionary { Source = source });
    }
}

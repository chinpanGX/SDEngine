using System.IO;
using AvalonDock;
using AvalonDock.Serializer.Xml;
using SDEngine.Editor.Core.Layout;
using SDEngine.Editor.Core.Settings;

namespace SDEngine.Editor.Layout;

/// <summary>
/// ドッキングの配置を保存し、復元する（FR-EDT-04）。
/// 起動時は、保存したレイアウト（<see cref="EditorSettingsPaths.LayoutFile"/>）があればそれを、無い、または読めないときは
/// 既定レイアウト（<c>DefaultLayout.xml</c>）を読む。読めないときは、警告を <c>warn</c> に渡す。
/// </summary>
public sealed class LayoutPersistence
{
    private readonly EditorSettingsPaths _paths;
    private readonly Action<string> _warn;

    /// <param name="paths">設定のフォルダ。</param>
    /// <param name="warn">警告の出力先（Console に出せるようになるまでは、デバッガの出力）。</param>
    public LayoutPersistence(EditorSettingsPaths paths, Action<string> warn)
    {
        _paths = paths;
        _warn = warn;
    }

    /// <summary>既定レイアウトのファイル。ビルドで exe の隣の <c>Layout/</c> にコピーされる。</summary>
    public static string DefaultLayoutFile { get; } = Path.Combine(AppContext.BaseDirectory, "Layout", "DefaultLayout.xml");

    public void Load(DockingManager manager)
    {
        var saved = _paths.LayoutFile;
        if (File.Exists(saved))
        {
            var failure = TryDeserialize(manager, saved);
            if (failure is null)
            {
                return;
            }
            _warn($"保存したレイアウトを読めないので、既定レイアウトで起動する（{saved}）: {failure}");
        }

        var defaultFailure = TryDeserialize(manager, DefaultLayoutFile);
        if (defaultFailure is not null)
        {
            // 既定レイアウトが読めないのは、配布物の不具合。続けても配置が空になるので、止める
            throw new InvalidOperationException($"既定レイアウトを読めない（{DefaultLayoutFile}）: {defaultFailure}");
        }
    }

    public void Save(DockingManager manager)
    {
        var file = _paths.LayoutFile;
        var temporary = Path.Combine(_paths.Directory, $"Layout.{Guid.NewGuid():N}.tmp");
        var ownsTemporary = false;
        try
        {
            Directory.CreateDirectory(_paths.Directory);
            // 途中で止まっても、保存済みのレイアウトを壊さないように、いったん別のファイルに書いてから置き換える
            using (var stream = new FileStream(temporary, FileMode.CreateNew, FileAccess.Write))
            {
                ownsTemporary = true;
                new XmlLayoutSerializer(manager).Serialize(stream);
            }
            File.Move(temporary, file, overwrite: true);
            ownsTemporary = false;
        }
        catch (Exception exception) when (exception is IOException or UnauthorizedAccessException or InvalidOperationException)
        {
            _warn($"レイアウトを保存できない（{file}）: {exception.Message}");
        }
        finally
        {
            if (ownsTemporary)
            {
                try
                {
                    File.Delete(temporary);
                }
                catch (Exception exception) when (exception is IOException or UnauthorizedAccessException)
                {
                    _warn($"レイアウトの一時ファイルを削除できない（{temporary}）: {exception.Message}");
                }
            }
        }
    }

    // 読めたら null、読めなければ理由を返す。
    private static string? TryDeserialize(DockingManager manager, string file)
    {
        var missing = new HashSet<string>(PanelIds.All, StringComparer.Ordinal);
        var problems = new List<string>();
        var serializer = new XmlLayoutSerializer(manager);
        serializer.LayoutSerializationCallback += (_, e) =>
        {
            var id = e.Model.ContentId;
            if (id is null || !PanelIds.All.Contains(id))
            {
                problems.Add($"知らないパネルがある: {id ?? "(ContentId なし)"}");
                e.Cancel = true;
            }
            else if (!missing.Remove(id))
            {
                problems.Add($"パネルが重複している: {id}");
                e.Cancel = true;
            }
            else
            {
                e.Content = new PlaceholderPanel(id);
            }
        };

        try
        {
            using var stream = File.OpenRead(file);
            serializer.Deserialize(stream);
        }
        catch (Exception exception) when (exception is not OutOfMemoryException)
        {
            return exception.Message;
        }

        if (missing.Count != 0)
        {
            problems.Add($"パネルが欠落している: {string.Join(", ", missing)}");
        }
        return problems.Count == 0 ? null : string.Join("、", problems);
    }
}

using System.Runtime.ExceptionServices;
using System.Windows;
using System.Windows.Automation;
using System.Windows.Controls;
using System.Windows.Media;
using System.Windows.Media.Imaging;
using System.Windows.Threading;
using SDEngine.Editor;
using SDEngine.Editor.Core.Animator;
using SDEngine.Editor.Core.Assets;
using SDEngine.Editor.Core.Console;
using SDEngine.Editor.Core.Data;
using SDEngine.Editor.Core.Hierarchy;
using SDEngine.Editor.Core.Inspector;
using SDEngine.Editor.Core.Layout;
using SDEngine.Editor.Core.Playback;
using SDEngine.Editor.Core.Project;
using SDEngine.Editor.Core.Protocol;
using SDEngine.Editor.Core.Registration;
using SDEngine.Editor.Core.Schema;
using SDEngine.Editor.Core.Selection;
using SDEngine.Editor.Core.Settings;
using SDEngine.Editor.Core.Shell;
using SDEngine.Editor.Core.Sync;
using SDEngine.Editor.Core.Undo;
using SDEngine.Editor.Platform;
using SDEngine.Editor.Registration;
using SDEngine.Editor.Shell;
using SDEngine.Editor.Themes;

namespace SDEngine.Tests.VisualCapture;

/// <summary>
/// エディタのパネルとメインのツールバーを、窓にもドッキングにも入れずに 1 つずつ作って、PNG に書く。
/// MainWindow を使わないのは、MainWindow がリポジトリの Assets/ を開き、起動時にスクリプトのビルドも動かすため
/// （テスト用のプロジェクトを渡せない）。ViewModel と画面の作り方は、MainWindow と同じにする。ランタイムにはつながない。
/// </summary>
internal static class EditorPanelCapture
{
    private const string BodyFontName = "Noto Sans JP";
    private const string MainToolbarId = "MainToolbar";

    /// <summary>
    /// 項目の撮影の指定を、順に <paramref name="output"/>/&lt;name&gt;.png に書く。
    /// expand、select、element の名前が見つからないときと、本文のフォントを引けないときは
    /// <see cref="InvalidOperationException"/>（違う状態の画像を、golden の候補にしないため）。
    /// </summary>
    public static void Capture(string root, SchemaDocument schema, VisualItem item, string output)
    {
        // WPF の部品は STA のスレッドでしか作れない。呼ぶ側（非同期の Main）は MTA。
        ExceptionDispatchInfo? failure = null;
        var thread = new Thread(() =>
        {
            try
            {
                CaptureOnUiThread(root, schema, item, output);
            }
            catch (Exception error)
            {
                failure = ExceptionDispatchInfo.Capture(error);
            }
        });
        thread.SetApartmentState(ApartmentState.STA);
        thread.Start();
        thread.Join();
        failure?.Throw();
    }

    private static void CaptureOnUiThread(string root, SchemaDocument schema, VisualItem item, string output)
    {
        // テーマの辞書は pack の URI で読む。Application を作ると、その URI が使えるようになる。
        var application = new Application { ShutdownMode = ShutdownMode.OnExplicitShutdown };
        ThemeResources.Load(application.Resources);
        foreach (var shot in item.EditorShots)
        {
            CaptureShot(root, schema, item, shot, output);
        }
    }

    private static void CaptureShot(string root, SchemaDocument schema, VisualItem item, EditorShot shot, string output)
    {
        var scene = new SceneDocument();
        var selection = new SelectionService();
        var undo = new UndoStack();
        var arguments = new List<string> { "--test-scene", Path.Combine(root, shot.Scene) };
        // Project の select はフォルダ、Animator の select は Controller のパス。エンティティの名前ではない。
        if (shot.Select is not null && shot.Panel is not (PanelIds.Project or PanelIds.Animator))
        {
            arguments.AddRange(["--select", shot.Select]);
        }
        TestSceneOptions.FromArgs(arguments).Apply(scene, selection, schema);

        object viewModel = shot.Panel switch
        {
            PanelIds.Hierarchy => CreateHierarchy(scene, selection, undo, shot),
            PanelIds.Project => CreateProject(Path.Combine(root, item.EditorProject!), shot),
            PanelIds.Inspector => CreateInspector(scene, selection, undo, schema, shot),
            PanelIds.Console => CreateConsole(shot),
            PanelIds.Animator => CreateAnimator(Path.Combine(root, item.EditorProject!), scene, selection, undo, shot),
            MainToolbarId => CreateToolbar(),
            _ => throw new InvalidOperationException($"撮れないパネル: {shot.Panel}"),
        };

        var host = new ContentControl { Content = CreateView(shot.Panel, viewModel) };
        // 本文のフォント、文字の大きさ、文字の色は、エディタではテーマの Window のスタイルが決める。窓が無いので、同じ値をここで渡す。
        host.SetResourceReference(Control.FontFamilyProperty, "UiFontFamily");
        host.SetResourceReference(Control.FontSizeProperty, "BodyFontSize");
        host.SetResourceReference(Control.ForegroundProperty, "TextColorBrush");
        RequireBodyFont(host.FontFamily);
        // 開発機の表示倍率で、画像が変わらないようにする。
        VisualTreeHelper.SetRootDpi(host, new DpiScale(1, 1));

        var size = new Size(item.Width, item.Height);
        // 1 回目の空き待ちで、バインディングと遅れて作られる行が入る。2 回目で、その行を並べる。
        for (var pass = 0; pass < 2; pass++)
        {
            host.Measure(size);
            host.Arrange(new Rect(size));
            host.UpdateLayout();
            host.Dispatcher.Invoke(() => { }, DispatcherPriority.ApplicationIdle);
        }
        var bitmap = new RenderTargetBitmap(item.Width, item.Height, 96, 96, PixelFormats.Pbgra32);
        bitmap.Render(host);

        var encoder = new PngBitmapEncoder();
        encoder.Frames.Add(BitmapFrame.Create(shot.Element is null ? bitmap : Crop(bitmap, host, shot.Element, size)));
        using var stream = File.Create(Path.Combine(output, shot.Name + ".png"));
        encoder.Save(stream);
    }

    private static FrameworkElement CreateView(string panel, object viewModel)
    {
        // ツールバーはパネルとして登録されない。MainWindow に直接置かれる。
        if (panel == MainToolbarId)
        {
            return new MainToolbar { DataContext = viewModel };
        }
        var catalog = PanelCatalog.Scan([typeof(App).Assembly, typeof(EditorRegistry).Assembly]);
        catalog.ViewModelProvider = type => type == viewModel.GetType() ? viewModel : null;
        return catalog.CreateView(panel);
    }

    private static AnimatorWindowViewModel CreateAnimator(
        string projectFolder, SceneDocument scene, SelectionService entitySelection, UndoStack undo, EditorShot shot)
    {
        // 選択を入れてから作る。エディタが、起動の引数で選んだアセットを出すときと同じ順。
        var selection = new AssetSelectionService();
        selection.Select(shot.Select ?? throw new InvalidOperationException("Animator の項目には、select に Controller のパスを書く"));
        var documents = new OpenAssetDocuments(new DirtyAssetTracker(), new DisconnectedChannel(), null, null);
        var animator = new AnimatorWindowViewModel(
            documents, undo, selection, relative => Path.Combine(projectFolder, relative), entitySelection, null, _ => { },
            scene, null, new AnimatorLiveState(new DisconnectedChannel(), new PlaybackViewModel(new DisconnectedChannel())));
        if (animator.Document is null)
        {
            throw new InvalidOperationException($"select の Controller を開けない: {shot.Select}");
        }
        return animator;
    }

    private static ToolbarViewModel CreateToolbar()
    {
        var channel = new DisconnectedChannel();
        return new ToolbarViewModel(new ToolState(channel), new PlaybackViewModel(channel));
    }

    private static ConsoleViewModel CreateConsole(EditorShot shot)
    {
        var console = new ConsoleViewModel();
        console.AddRange(shot.ConsoleLines);
        console.SelectedEntry = console.VisibleEntries[^1];
        return console;
    }

    private static HierarchyPanelViewModel CreateHierarchy(SceneDocument scene, SelectionService selection, UndoStack undo, EditorShot shot)
    {
        var hierarchy = new HierarchyViewModel(scene, selection, undo);
        // 読んだ直後は根が開いている。書いた行だけを開いた形にする。
        hierarchy.CollapseAll();
        foreach (var name in shot.Expand)
        {
            var entity = scene.Entities().FirstOrDefault(entity =>
                entity.FindComponent(EntityInfoView.TypeName) is { } info && new EntityInfoView(info).Name == name);
            var row = (entity is null ? null : hierarchy.FindRow(entity.Id))
                ?? throw new InvalidOperationException($"expand の名前のエンティティがシーンに無い: {name}");
            row.IsExpanded = true;
        }
        return new HierarchyPanelViewModel(hierarchy);
    }

    private static ProjectViewModel CreateProject(string projectFolder, EditorShot shot)
    {
        // AssetDatabase は渡さない。渡すと、テスト用のプロジェクトに .meta が作られる。
        var project = new ProjectViewModel(new PhysicalAssetFileSystem(projectFolder));
        foreach (var path in shot.Expand)
        {
            var folder = FindFolder(project.Folders, path)
                ?? throw new InvalidOperationException($"expand のフォルダがプロジェクトに無い: {path}");
            folder.IsExpanded = true;
        }
        if (shot.Select is not null)
        {
            project.NavigateCommand.Execute(shot.Select);
            // 無いフォルダを渡すと、何もせずに戻る。
            if (project.SelectedFolder?.RelativePath != shot.Select)
            {
                throw new InvalidOperationException($"select のフォルダがプロジェクトに無い: {shot.Select}");
            }
        }
        return project;
    }

    private static FolderNodeViewModel? FindFolder(IEnumerable<FolderNodeViewModel> folders, string path)
    {
        foreach (var folder in folders)
        {
            if ((folder.RelativePath == path ? folder : FindFolder(folder.Children, path)) is { } found)
            {
                return found;
            }
        }
        return null;
    }

    private static InspectorPanelViewModel CreateInspector(
        SceneDocument scene, SelectionService selection, UndoStack undo, SchemaDocument schema, EditorShot shot)
    {
        var inspector = new InspectorViewModel(scene, selection, undo, schema, new ShellBrowser());
        // 作った直後は、どのコンポーネントも開いている。書いたものだけを開いた形にする。
        foreach (var component in inspector.Components)
        {
            component.IsExpanded = false;
        }
        foreach (var name in shot.Expand)
        {
            var component = inspector.Components.FirstOrDefault(component => component.TypeName == name)
                ?? throw new InvalidOperationException($"expand の型のコンポーネントが、選んだエンティティに無い: {name}");
            component.IsExpanded = true;
        }
        return new InspectorPanelViewModel(inspector);
    }

    // WPF は、フォントが見つからなくても例外を出さず、別のフォントで描く。その画像を書かない。
    private static void RequireBodyFont(FontFamily family)
    {
        foreach (var weight in new[] { FontWeights.Normal, FontWeights.Bold })
        {
            var typeface = new Typeface(family, FontStyles.Normal, weight, FontStretches.Normal);
            if (!typeface.TryGetGlyphTypeface(out var glyphs) || !glyphs.FamilyNames.Values.Contains(BodyFontName))
            {
                throw new InvalidOperationException($"本文のフォント {BodyFontName} を引けない");
            }
        }
    }

    private static BitmapSource Crop(BitmapSource bitmap, ContentControl host, string automationId, Size size)
    {
        var element = FindByAutomationId(host, automationId)
            ?? throw new InvalidOperationException($"element の AutomationId の部品がパネルに無い: {automationId}");
        var bounds = element.TransformToAncestor(host).TransformBounds(new Rect(element.RenderSize));
        bounds.Intersect(new Rect(size));
        // 4 つの辺を別々に四捨五入する。切り上げだと、200.0000001 のような計算の誤差で 1 px 増える。
        // 幅と高さを別に丸めると、右と下の辺が隣の画素にずれる。
        static int Round(double value) => (int)Math.Round(value, MidpointRounding.AwayFromZero);
        var (left, top) = bounds.IsEmpty ? (0, 0) : (Round(bounds.Left), Round(bounds.Top));
        var (right, bottom) = bounds.IsEmpty ? (0, 0) : (Round(bounds.Right), Round(bounds.Bottom));
        if (right <= left || bottom <= top)
        {
            throw new InvalidOperationException($"element の部品がパネルの範囲に無い: {automationId}");
        }
        return new CroppedBitmap(bitmap, new Int32Rect(left, top, right - left, bottom - top));
    }

    private static FrameworkElement? FindByAutomationId(DependencyObject parent, string automationId)
    {
        for (var index = 0; index < VisualTreeHelper.GetChildrenCount(parent); index++)
        {
            var child = VisualTreeHelper.GetChild(parent, index);
            if (child is FrameworkElement element && AutomationProperties.GetAutomationId(element) == automationId)
            {
                return element;
            }
            if (FindByAutomationId(child, automationId) is { } found)
            {
                return found;
            }
        }
        return null;
    }

    /// <summary>つながらない窓口。再生の状態は止まったまま、ツールの選択は既定のままになる。</summary>
    private sealed class DisconnectedChannel : IRuntimeChannel
    {
        public bool IsConnected => false;

        public event Action? Connected { add { } remove { } }

        public event Action? Disconnected { add { } remove { } }

        public event Action<Envelope>? MessageReceived { add { } remove { } }

        public SendResult Send(Envelope envelope) => SendResult.NotConnected;
    }
}

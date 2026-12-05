using System.Windows;
using System.Windows.Controls;
using System.Windows.Controls.Primitives;
using System.Windows.Media;
using SDEngine.Editor.Core.Inspector;
using SDEngine.Editor.Hierarchy;
using SDEngine.Editor.Inspector;
using SDEngine.Editor.Lighting;
using SDEngine.Editor.Project;
using SDEngine.Editor.SceneView;
using SDEngine.Editor.Themes;
using Xunit;

namespace SDEngine.Editor.Windows.Tests.Theme;

/// <summary>
/// 実際のパネルの入力部品（ComboBox、選択行、TextBox）が、テーマのキーのブラシに解決され、文字と背景のコントラストが 4.5:1 以上。
/// 画素は見ず、テストのプロセスの中で WPF の部品のブラシを調べる。ホバーは本物のマウスを使わず、テンプレートのトリガの値を読む。
/// </summary>
public sealed class ThemeInputPartsTests
{
    private const double MinContrast = 4.5;

    [Fact]
    public void ComboBoxOfSceneViewToolbarResolvesToThemeBrushes() => StaTest.Run(() =>
    {
        var resources = EnsureThemedApplication();
        var toolbar = new SceneViewToolbar { DataContext = new ToolbarData() };
        Host(toolbar, window =>
        {
            var combo = FindFirst<ComboBox>(toolbar, _ => true);

            // 閉じた状態
            var toggle = TemplatePart<ToggleButton>(combo, "ToggleButton");
            AssertPart(TemplatePart<Border>(toggle, "Root").Background, combo.Foreground, resources, "InputBackgroundBrush");
            AssertHoverTrigger(toggle.Template, combo.Foreground, resources);

            // ポップアップ
            combo.IsDropDownOpen = true;
            var popup = TemplatePart<Popup>(combo, "PART_Popup");
            var dropDown = Assert.IsAssignableFrom<Border>(popup.Child);
            dropDown.UpdateLayout();
            AssertPart(dropDown.Background, combo.Foreground, resources, "PanelBackgroundBrush");

            // 項目（通常、ホバー、選択）
            combo.SelectedIndex = 0;
            dropDown.UpdateLayout();
            var selected = Assert.IsType<ComboBoxItem>(combo.ItemContainerGenerator.ContainerFromIndex(0));
            var normal = Assert.IsType<ComboBoxItem>(combo.ItemContainerGenerator.ContainerFromIndex(1));
            AssertPart(TemplatePart<Border>(selected, "Bd").Background, selected.Foreground, resources, "SelectionBackgroundBrush");
            AssertTransparentOn(TemplatePart<Border>(normal, "Bd").Background, normal.Foreground, dropDown.Background, resources);
            AssertHoverTrigger(normal.Template, normal.Foreground, resources);
            combo.IsDropDownOpen = false;
        });
    });

    [Fact]
    public void DisabledComboBoxResolvesToThemeBrushes() => StaTest.Run(() =>
    {
        var resources = EnsureThemedApplication();
        var panel = new LightingPanel();
        Host(panel, window =>
        {
            var combo = FindFirst<ComboBox>(panel, candidate => !candidate.IsEnabled);
            AssertBrush(combo.Foreground, resources, "SubTextColorBrush");
            var toggle = TemplatePart<ToggleButton>(combo, "ToggleButton");
            AssertPart(TemplatePart<Border>(toggle, "Root").Background, combo.Foreground, resources, "InputBackgroundBrush");
        });
    });

    [Fact]
    public void SelectedRowOfProjectPanelKeepsThemeBrushWithoutFocus() => StaTest.Run(() =>
    {
        var resources = EnsureThemedApplication();
        var panel = new ProjectPanel();
        var other = new TextBox();
        var stack = new StackPanel();
        stack.Children.Add(other);
        stack.Children.Add(panel);
        Host(stack, window =>
        {
            var tree = FindFirst<TreeView>(panel, _ => true);
            tree.Items.Add("Assets");
            tree.Items.Add("Packages");
            tree.UpdateLayout();
            var selected = Assert.IsType<TreeViewItem>(tree.ItemContainerGenerator.ContainerFromIndex(0));
            selected.IsSelected = true;
            other.Focus();
            tree.UpdateLayout();
            Assert.False(Selector.GetIsSelectionActive(selected));
            AssertPart(TemplatePart<Border>(selected, "Bd").Background, selected.Foreground, resources, "SelectionBackgroundBrush");
            // 選択は左端の帯でも示す。縦の補助線は、項目を開いたときだけ出る。
            var row = TemplatePart<Border>(selected, "Bd");
            Assert.Equal(new Thickness(2, 0, 0, 0), row.BorderThickness);
            Assert.Equal(((SolidColorBrush)resources["TextColorBrush"]).Color, Assert.IsType<SolidColorBrush>(row.BorderBrush).Color);
            var guide = TemplatePart<Border>(selected, "Guide");
            Assert.Equal(Visibility.Collapsed, guide.Visibility);
            selected.IsExpanded = true;
            tree.UpdateLayout();
            Assert.Equal(Visibility.Visible, guide.Visibility);
            var normal = Assert.IsType<TreeViewItem>(tree.ItemContainerGenerator.ContainerFromIndex(1));
            AssertHoverTrigger(normal.Template, normal.Foreground, resources);
        });
    });

    [Fact]
    public void SelectedRowOfAssetPickerKeepsThemeBrushWithoutFocus() => StaTest.Run(() =>
    {
        var resources = EnsureThemedApplication();
        var window = PickerWindow();
        Show(window, () =>
        {
            var list = (ListBox)window.FindName("ItemList");
            list.SelectedIndex = 1;
            ((TextBox)window.FindName("SearchBox")).Focus();
            list.UpdateLayout();
            var selected = Assert.IsType<ListBoxItem>(list.ItemContainerGenerator.ContainerFromIndex(1));
            Assert.False(Selector.GetIsSelectionActive(selected));
            AssertPart(TemplatePart<Border>(selected, "Bd").Background, selected.Foreground, resources, "SelectionBackgroundBrush");
            var normal = Assert.IsType<ListBoxItem>(list.ItemContainerGenerator.ContainerFromIndex(0));
            AssertHoverTrigger(normal.Template, normal.Foreground, resources);
        });
    });

    /// <summary>
    /// Hierarchy の行は、選択とホバーを、塗りと左端の帯の両方で示す。帯の色は、一覧の背景と 3:1 以上の差がある（文字でない部品の目安）。
    /// </summary>
    [Fact]
    public void HierarchyRowShowsSelectionAndHoverWithFillAndAccentBar() => StaTest.Run(() =>
    {
        var resources = EnsureThemedApplication();
        var rows = (ListBox)new HierarchyPanel().FindName("RowList");
        Assert.Same(resources["TreeRowItem"], rows.ItemContainerStyle.BasedOn);

        // 行のデータに頼らずに入れ物だけを調べるため、同じスタイルを別の一覧に付ける。
        var list = new ListBox { ItemContainerStyle = rows.ItemContainerStyle, Background = rows.Background };
        list.Items.Add("Parent");
        list.Items.Add("Child");
        Host(list, window =>
        {
            list.SelectedIndex = 0;
            list.UpdateLayout();
            var selected = Assert.IsType<ListBoxItem>(list.ItemContainerGenerator.ContainerFromIndex(0));
            var selectedBar = TemplatePart<Border>(selected, "Bd");
            AssertPart(selectedBar.Background, selected.Foreground, resources, "SelectionBackgroundBrush");
            AssertBrush(selectedBar.BorderBrush, resources, "TextColorBrush");
            Assert.True(selectedBar.BorderThickness.Left >= 2);

            var normal = Assert.IsType<ListBoxItem>(list.ItemContainerGenerator.ContainerFromIndex(1));
            Assert.Equal(0, Assert.IsType<SolidColorBrush>(TemplatePart<Border>(normal, "Bd").BorderBrush).Color.A);
            AssertHoverTrigger(normal.Template, normal.Foreground, resources);
            var hover = Assert.Single(normal.Template.Triggers.OfType<MultiTrigger>());
            Assert.Contains(hover.Setters.OfType<Setter>(), setter => setter.Property == Border.BorderBrushProperty
                && setter.Value is DynamicResourceExtension { ResourceKey: "SubTextColorBrush" });

            var back = Assert.IsType<SolidColorBrush>(list.Background).Color;
            foreach (var key in new[] { "TextColorBrush", "SubTextColorBrush" })
            {
                var bar = Assert.IsType<SolidColorBrush>(resources[key]).Color;
                Assert.True(Ratio(bar, back) >= 3, $"帯の色 {key} が一覧の背景と見分けにくい: {Ratio(bar, back):0.00}");
            }
        });
    });

    [Fact]
    public void FocusedTextBoxResolvesToThemeBrushes() => StaTest.Run(() =>
    {
        var resources = EnsureThemedApplication();
        var window = PickerWindow();
        Show(window, () =>
        {
            var box = (TextBox)window.FindName("SearchBox");
            box.Focus();
            box.UpdateLayout();
            AssertBrush(box.Foreground, resources, "TextColorBrush");
            AssertPart(TemplatePart<Border>(box, "Root").Background, box.Foreground, resources, "InputBackgroundBrush");
        });
    });

    private static readonly object ThemeLock = new();

    /// <summary>パネルの XAML は StaticResource でテーマのスタイルを引くので、テーマを Application の辞書に読む。</summary>
    internal static ResourceDictionary EnsureThemedApplication()
    {
        ThemeBrushTests.EnsureApplication();
        lock (ThemeLock)
        {
            var resources = Application.Current.Resources;
            ThemeResources.Load(resources);
            return resources;
        }
    }

    private static AssetPickerWindow PickerWindow()
    {
        var model = new AssetPickerViewModel("Select Texture",
            _ => [new PickerItem("Albedo", "Assets/Albedo.png", null), new PickerItem("Normal", "Assets/Normal.png", null)],
            _ => { });
        return new AssetPickerWindow(model) { ShowActivated = false, ShowInTaskbar = false };
    }

    internal static void Host(FrameworkElement content, Action<Window> check)
    {
        var window = new Window { Content = content, Width = 600, Height = 400, ShowActivated = false, ShowInTaskbar = false };
        Show(window, () => check(window));
    }

    private static void Show(Window window, Action check)
    {
        window.Show();
        try
        {
            window.UpdateLayout();
            check();
        }
        finally
        {
            window.Close();
        }
    }

    /// <summary>背景がテーマのキーのブラシと同じ色で、文字の色とのコントラストが 4.5:1 以上。</summary>
    private static void AssertPart(Brush? background, Brush? foreground, ResourceDictionary resources, string backgroundKey)
    {
        AssertBrush(background, resources, backgroundKey);
        AssertContrast(foreground, background);
    }

    /// <summary>透明な背景の項目は、下のポップアップの背景との組で調べる。</summary>
    private static void AssertTransparentOn(Brush? background, Brush? foreground, Brush? below, ResourceDictionary resources)
    {
        var solid = Assert.IsType<SolidColorBrush>(background);
        Assert.Equal(0, solid.Color.A);
        AssertPart(below, foreground, resources, "PanelBackgroundBrush");
    }

    /// <summary>テンプレートのトリガに、背景を HoverBackgroundBrush にする Setter があり、文字とのコントラストが 4.5:1 以上。</summary>
    private static void AssertHoverTrigger(ControlTemplate template, Brush? foreground, ResourceDictionary resources)
    {
        var setters = template.Triggers.SelectMany(trigger => trigger switch
        {
            Trigger single => single.Setters,
            MultiTrigger multi => multi.Setters,
            _ => [],
        }).OfType<Setter>();
        var hover = Assert.Single(setters, setter => setter.Property == Panel.BackgroundProperty || setter.Property == Border.BackgroundProperty
            ? setter.Value is DynamicResourceExtension { ResourceKey: "HoverBackgroundBrush" }
            : false);
        Assert.NotNull(hover);
        AssertContrast(foreground, resources["HoverBackgroundBrush"] as Brush);
    }

    private static void AssertBrush(Brush? actual, ResourceDictionary resources, string key)
    {
        var expected = Assert.IsType<SolidColorBrush>(resources[key]);
        var solid = Assert.IsType<SolidColorBrush>(actual);
        Assert.Equal(expected.Color, solid.Color);
    }

    private static void AssertContrast(Brush? foreground, Brush? background)
    {
        var fore = Assert.IsType<SolidColorBrush>(foreground).Color;
        var back = Assert.IsType<SolidColorBrush>(background).Color;
        var ratio = Ratio(fore, back);
        Assert.True(ratio >= MinContrast, $"コントラストが足りない: {fore} と {back} で {ratio:0.00}");
    }

    /// <summary>WCAG 2 のコントラスト比（Tests/Editor.Tests/Theme/Contrast.cs と同じ式）。</summary>
    internal static double Ratio(Color a, Color b)
    {
        var la = Luminance(a);
        var lb = Luminance(b);
        return (Math.Max(la, lb) + 0.05) / (Math.Min(la, lb) + 0.05);
    }

    private static double Luminance(Color color)
    {
        static double Linear(byte channel)
        {
            var c = channel / 255.0;
            return c <= 0.03928 ? c / 12.92 : Math.Pow((c + 0.055) / 1.055, 2.4);
        }
        return 0.2126 * Linear(color.R) + 0.7152 * Linear(color.G) + 0.0722 * Linear(color.B);
    }

    internal static T TemplatePart<T>(Control control, string name) where T : class
    {
        control.ApplyTemplate();
        return control.Template.FindName(name, control) as T
            ?? throw new InvalidOperationException($"{control.GetType().Name} のテンプレートに {name}（{typeof(T).Name}）が無い");
    }

    internal static T FindFirst<T>(DependencyObject root, Func<T, bool> match) where T : DependencyObject
    {
        return FindFirstOrNull(root, match) ?? throw new InvalidOperationException($"{typeof(T).Name} が見つからない");
    }

    private static T? FindFirstOrNull<T>(DependencyObject root, Func<T, bool> match) where T : DependencyObject
    {
        for (var i = 0; i < VisualTreeHelper.GetChildrenCount(root); i++)
        {
            var child = VisualTreeHelper.GetChild(root, i);
            if (child is T found && match(found))
            {
                return found;
            }
            var nested = FindFirstOrNull(child, match);
            if (nested is not null)
            {
                return nested;
            }
        }
        return null;
    }

    /// <summary>SceneViewToolbar の結び付け先。ComboBox に並べる項目だけを持つ。</summary>
    private sealed class ToolbarData
    {
        public string[] DrawModes { get; } = ["Shaded", "Wireframe", "ShadedWireframe"];

        public string? SelectedDrawMode { get; set; }

        public string[] DebugViewModes { get; } = ["None", "Albedo"];

        public string? SelectedDebugViewMode { get; set; }
    }
}

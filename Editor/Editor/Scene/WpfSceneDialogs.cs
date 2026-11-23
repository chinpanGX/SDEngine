using System.IO;
using System.Windows;
using System.Windows.Controls;
using Microsoft.Win32;
using SDEngine.Editor.Core.Scene;

namespace SDEngine.Editor.Scene;

/// <summary>
/// シーンのファイルの選択と、未保存の確認の画面（FR-EDT-09）。シーンのファイルは、既定でプロジェクトの <c>Assets/Scenes/</c> から選ぶ（D-ENG-52）。
/// </summary>
internal sealed class WpfSceneDialogs : ISceneFileDialogs, IUnsavedChangesPrompt
{
    private const string Filter = "Scene (*.scene)|*.scene|All files (*.*)|*.*";

    private readonly Window _owner;
    private readonly string? _projectRoot;

    /// <param name="projectRoot">プロジェクトの根（Assets/ のあるフォルダ）。無ければ null。</param>
    public WpfSceneDialogs(Window owner, string? projectRoot)
    {
        _owner = owner;
        _projectRoot = projectRoot;
    }

    public string? AskSavePath(string? currentPath)
    {
        var dialog = new SaveFileDialog
        {
            Title = "Save Scene",
            Filter = Filter,
            DefaultExt = SaveService.SceneExtension,
            AddExtension = true,
            OverwritePrompt = true,
            InitialDirectory = InitialDirectory(currentPath),
            FileName = currentPath is null ? "New Scene" : Path.GetFileName(currentPath),
        };
        return dialog.ShowDialog(_owner) == true ? dialog.FileName : null;
    }

    public string? AskOpenPath()
    {
        var dialog = new OpenFileDialog
        {
            Title = "Open Scene",
            Filter = Filter,
            CheckFileExists = true,
            InitialDirectory = InitialDirectory(null),
        };
        return dialog.ShowDialog(_owner) == true ? dialog.FileName : null;
    }

    public UnsavedChoice Ask(string? sceneName, IReadOnlyList<string> unsavedAssetNames)
    {
        var lines = new List<string>();
        if (sceneName is not null)
        {
            lines.Add($"シーン: {sceneName}");
        }
        lines.AddRange(unsavedAssetNames.Select(name => $"アセット: {name}"));
        var choice = UnsavedChoice.Cancel;

        var window = new Window
        {
            Title = "Unsaved changes",
            Owner = _owner,
            WindowStartupLocation = WindowStartupLocation.CenterOwner,
            SizeToContent = SizeToContent.WidthAndHeight,
            ResizeMode = ResizeMode.NoResize,
            ShowInTaskbar = false,
            MinWidth = 360,
        };
        var panel = new StackPanel { Margin = new Thickness(16) };
        panel.Children.Add(new TextBlock { Text = "未保存の変更があります。保存しますか。", Margin = new Thickness(0, 0, 0, 8) });
        panel.Children.Add(new TextBlock { Text = string.Join(Environment.NewLine, lines), Margin = new Thickness(0, 0, 0, 12) });
        var buttons = new StackPanel { Orientation = Orientation.Horizontal, HorizontalAlignment = HorizontalAlignment.Right };
        Button Make(string text, string automationId, UnsavedChoice result, bool isDefault = false, bool isCancel = false)
        {
            var button = new Button
            {
                Content = text,
                MinWidth = 90,
                Margin = new Thickness(6, 0, 0, 0),
                IsDefault = isDefault,
                IsCancel = isCancel,
            };
            System.Windows.Automation.AutomationProperties.SetAutomationId(button, automationId);
            button.Click += (_, _) =>
            {
                choice = result;
                window.DialogResult = result != UnsavedChoice.Cancel;
            };
            return button;
        }
        buttons.Children.Add(Make("Save", "Unsaved.Save", UnsavedChoice.Save, isDefault: true));
        buttons.Children.Add(Make("Don't Save", "Unsaved.DontSave", UnsavedChoice.DontSave));
        buttons.Children.Add(Make("Cancel", "Unsaved.Cancel", UnsavedChoice.Cancel, isCancel: true));
        panel.Children.Add(buttons);
        window.Content = panel;
        System.Windows.Automation.AutomationProperties.SetAutomationId(window, "UnsavedChangesDialog");
        window.ShowDialog();
        return choice;
    }

    // 保存先の既定は、開いているシーンのフォルダ、無ければ Assets/Scenes（あれば）、Assets、プロジェクトの根の順。
    private string InitialDirectory(string? currentPath)
    {
        if (currentPath is not null && Path.GetDirectoryName(currentPath) is { Length: > 0 } current && Directory.Exists(current))
        {
            return current;
        }
        if (_projectRoot is not null)
        {
            foreach (var candidate in new[] { Path.Combine(_projectRoot, "Assets", "Scenes"), Path.Combine(_projectRoot, "Assets"), _projectRoot })
            {
                if (Directory.Exists(candidate))
                {
                    return candidate;
                }
            }
        }
        return Directory.GetCurrentDirectory();
    }
}

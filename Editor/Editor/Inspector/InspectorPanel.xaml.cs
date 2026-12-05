using System.Windows;
using System.Windows.Controls;
using System.Windows.Controls.Primitives;
using System.Windows.Data;
using System.Windows.Input;
using SDEngine.Editor.Core.Inspector;
using SDEngine.Editor.Registration;

namespace SDEngine.Editor.Inspector;

/// <summary>Inspector パネルの画面。ViewModel は <see cref="InspectorPanelViewModel"/>（中身は InspectorViewModel）。</summary>
[EditorPanelView(typeof(InspectorPanelViewModel))]
public partial class InspectorPanel : UserControl
{
    private Window? _overridesWindow;

    public InspectorPanel()
    {
        InitializeComponent();
    }

    // 名前は Enter で確定する。フォーカスが外れたときの確定は結び付け（LostFocus）が行い、
    // Enter のあとに外れても、変わっていなければ確定しない（Undo は 1 回）。
    private void OnNameKeyDown(object sender, KeyEventArgs e)
    {
        if (e.Key == Key.Enter && sender is TextBox textBox)
        {
            BindingOperations.GetBindingExpression(textBox, TextBox.TextProperty)?.UpdateSource();
            e.Handled = true;
        }
    }

    // Add Component は、開くたびに新しい ViewModel を作る（検索文字が空から始まる）。閉じたら捨てる。
    private void OnAddComponentClick(object sender, RoutedEventArgs e)
    {
        if ((DataContext as InspectorPanelViewModel)?.Inspector?.CreateAddComponent() is { } popup)
        {
            var content = new AddComponentPopup { DataContext = popup };
            content.Added += OnComponentAdded;
            AddComponentHost.Child = content;
            AddComponentHost.IsOpen = true;
        }
    }

    private void OnComponentAdded(object? sender, EventArgs e)
    {
        AddComponentHost.IsOpen = false;
    }

    private void OnAddComponentClosed(object? sender, EventArgs e)
    {
        if (AddComponentHost.Child is AddComponentPopup { DataContext: IDisposable popup } content)
        {
            popup.Dispose();
            content.DataContext = null;
        }
        AddComponentHost.Child = null;
    }

    // 上書きの一覧を開いているあいだだけ、窓の入力を見張る。
    private void OnOverridesOpened(object? sender, EventArgs e)
    {
        _overridesWindow = Window.GetWindow(this);
        if (_overridesWindow is not null)
        {
            _overridesWindow.PreviewMouseDown += OnMouseDownOutsideOverrides;
            _overridesWindow.Deactivated += OnWindowDeactivatedWithOverrides;
        }
    }

    private void OnOverridesClosed(object? sender, EventArgs e)
    {
        if (_overridesWindow is not null)
        {
            _overridesWindow.PreviewMouseDown -= OnMouseDownOutsideOverrides;
            _overridesWindow.Deactivated -= OnWindowDeactivatedWithOverrides;
            _overridesWindow = null;
        }
    }

    // 一覧の中のクリックは、Popup の窓に届くので、ここには来ない。
    private void OnMouseDownOutsideOverrides(object sender, MouseButtonEventArgs e)
    {
        // Overrides のボタンは、自分のコマンドで閉じる（ここで閉じると、続くクリックでまた開く）。
        if (!OverridesButton.IsMouseOver)
        {
            OverridesHost.SetCurrentValue(Popup.IsOpenProperty, false);
        }
    }

    private void OnWindowDeactivatedWithOverrides(object? sender, EventArgs e)
    {
        OverridesHost.SetCurrentValue(Popup.IsOpenProperty, false);
    }
}

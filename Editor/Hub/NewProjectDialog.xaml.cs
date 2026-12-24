using System.Windows;
using SDEngine.Editor.Core.Hub;

namespace SDEngine.Hub;

/// <summary>新しいプロジェクトの名前と置き場所を聞く窓。Create を押すまで、フォルダは作らない。</summary>
public partial class NewProjectDialog : Window
{
    private readonly HubViewModel _hub;
    private bool _created;

    public NewProjectDialog(HubViewModel hub)
    {
        _hub = hub;
        // 前の操作の理由を、この窓に出さない。
        hub.ClearMessage();
        DataContext = hub;
        InitializeComponent();
        Closed += OnClosed;
    }

    private void OnBrowseClick(object sender, RoutedEventArgs e)
    {
        if (_hub.PickFolder() is { } folder)
        {
            LocationBox.Text = folder;
        }
    }

    private void OnCreateClick(object sender, RoutedEventArgs e)
    {
        _created = _hub.Create(LocationBox.Text, NameBox.Text);
        if (_created)
        {
            Close();
        }
    }

    private void OnCancelClick(object sender, RoutedEventArgs e) => Close();

    // 作れたあとの理由（起動や保存の失敗）は、Hub の窓に出すので残す。
    private void OnClosed(object? sender, EventArgs e)
    {
        if (!_created)
        {
            _hub.ClearMessage();
        }
    }
}

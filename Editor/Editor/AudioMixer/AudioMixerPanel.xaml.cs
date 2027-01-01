using System.ComponentModel;
using System.Globalization;
using System.Windows;
using System.Windows.Automation;
using System.Windows.Controls;
using System.Windows.Controls.Primitives;
using System.Windows.Data;
using System.Windows.Input;
using SDEngine.Editor.Core.AudioMixer;
using SDEngine.Editor.Registration;

namespace SDEngine.Editor.AudioMixer;

/// <summary>Audio Mixer のパネルの画面。ViewModel は <see cref="AudioMixerViewModel"/>。</summary>
[EditorPanelView(typeof(AudioMixerViewModel))]
public partial class AudioMixerPanel : UserControl
{
    private bool _dragging;

    public AudioMixerPanel()
    {
        InitializeComponent();
        DataContextChanged += (_, e) =>
        {
            if (e.OldValue is AudioMixerViewModel old)
            {
                old.PropertyChanged -= OnModelChanged;
                old.IsVisible = false;
            }
            if (e.NewValue is AudioMixerViewModel model)
            {
                model.PropertyChanged += OnModelChanged;
                model.IsVisible = IsLoaded;
            }
            ShowEmptyText();
        };
        ShowEmptyText();
    }

    private AudioMixerViewModel? Model => DataContext as AudioMixerViewModel;

    // 鳴っている大きさは、パネルが画面にあるあいだだけ購読する。
    private void OnLoaded(object sender, RoutedEventArgs e)
    {
        if (Model is { } model)
        {
            model.IsVisible = true;
        }
    }

    private void OnUnloaded(object sender, RoutedEventArgs e)
    {
        if (Model is { } model)
        {
            model.IsVisible = false;
        }
    }

    private void OnModelChanged(object? sender, PropertyChangedEventArgs e)
    {
        if (e.PropertyName == nameof(AudioMixerViewModel.HasMixer))
        {
            ShowEmptyText();
        }
    }

    private void ShowEmptyText()
    {
        EmptyText.Visibility = Model is { HasMixer: true } ? Visibility.Collapsed : Visibility.Visible;
    }

    private static T? Row<T>(object sender) where T : class => (sender as FrameworkElement)?.DataContext as T;

    private AudioMixerSnapshotRow? SelectedSnapshot => Model?.Snapshots.FirstOrDefault(row => row.IsSelected);

    private void OnSelectSnapshot(object sender, RoutedEventArgs e)
    {
        if (Row<AudioMixerSnapshotRow>(sender) is { } row)
        {
            Model?.SelectSnapshot(row.FileId);
        }
    }

    private void OnAddSnapshot(object sender, RoutedEventArgs e) => Model?.AddSnapshot();

    private void OnRemoveSnapshot(object sender, RoutedEventArgs e)
    {
        if (SelectedSnapshot is { } row)
        {
            Model?.RemoveSnapshot(row.FileId);
        }
    }

    private void OnSetStartSnapshot(object sender, RoutedEventArgs e)
    {
        if (SelectedSnapshot is { } row)
        {
            Model?.SetStartSnapshot(row.FileId);
        }
    }

    private void OnAddGroup(object sender, RoutedEventArgs e)
    {
        if (Row<AudioMixerGroupViewModel>(sender) is { } group)
        {
            Model?.AddGroup(group.FileId);
        }
    }

    private void OnRemoveGroup(object sender, RoutedEventArgs e)
    {
        if (Row<AudioMixerGroupViewModel>(sender) is { } group)
        {
            Model?.RemoveGroup(group.FileId);
        }
    }

    // 親にできるグループだけを、その場で並べる。木が変わるたびに、全部の行の一覧を作り直さないため。
    private void OnMoveTo(object sender, RoutedEventArgs e)
    {
        if (Model is not { } model || sender is not Button button || Row<AudioMixerGroupViewModel>(sender) is not { } group)
        {
            return;
        }
        var menu = new ContextMenu { PlacementTarget = button, Placement = PlacementMode.Bottom };
        foreach (var candidate in model.Groups.Where(candidate => model.CanSetParent(group.FileId, candidate.FileId)))
        {
            var parent = candidate.FileId;
            var item = new MenuItem { Header = candidate.Name };
            AutomationProperties.SetAutomationId(item, $"AudioMixer.Group.{group.FileId}.MoveTo.{parent}");
            item.Click += (_, _) => model.SetParent(group.FileId, parent);
            menu.Items.Add(item);
        }
        menu.IsOpen = true;
    }

    private void OnGroupDragMove(object sender, MouseEventArgs e)
    {
        if (e.LeftButton == MouseButtonState.Pressed && sender is FrameworkElement grip
            && Row<AudioMixerGroupViewModel>(sender) is { CanRemove: true } group)
        {
            DragDrop.DoDragDrop(grip, new DataObject(typeof(AudioMixerGroupViewModel), group), DragDropEffects.Move);
        }
    }

    private void OnGroupDragOver(object sender, DragEventArgs e)
    {
        if (e.Data.GetData(typeof(AudioMixerGroupViewModel)) is not AudioMixerGroupViewModel dragged)
        {
            return;
        }
        var canDrop = Row<AudioMixerGroupViewModel>(sender) is { } target && Model?.CanSetParent(dragged.FileId, target.FileId) == true;
        e.Effects = canDrop ? DragDropEffects.Move : DragDropEffects.None;
        e.Handled = true;
    }

    private void OnGroupDrop(object sender, DragEventArgs e)
    {
        if (e.Data.GetData(typeof(AudioMixerGroupViewModel)) is AudioMixerGroupViewModel dragged
            && Row<AudioMixerGroupViewModel>(sender) is { } target)
        {
            Model?.SetParent(dragged.FileId, target.FileId);
            e.Handled = true;
        }
    }

    private void OnExposeVolume(object sender, RoutedEventArgs e)
    {
        if (Row<AudioMixerGroupViewModel>(sender) is { } group)
        {
            Model?.ExposeVolume(group.FileId);
        }
    }

    private void OnUnexposeVolume(object sender, RoutedEventArgs e)
    {
        if (Row<AudioMixerExposedRow>(sender) is { } row)
        {
            Model?.UnexposeVolume(row.Index);
        }
    }

    // つまみは、ドラッグの間は値を書かず、離したときに 1 回だけ書く（Undo を 1 回にする）。
    // UI Automation の値の設定など、ドラッグでない変更はすぐ書く。
    private void OnDragStarted(object sender, DragStartedEventArgs e) => _dragging = true;

    private void OnVolumeDragCompleted(object sender, DragCompletedEventArgs e)
    {
        _dragging = false;
        CommitSlider(sender);
    }

    private void OnVolumeSlider(object sender, RoutedPropertyChangedEventArgs<double> e)
    {
        if (!_dragging)
        {
            CommitSlider(sender);
        }
    }

    private static void CommitSlider(object sender)
    {
        if (sender is Slider slider && Row<AudioMixerGroupViewModel>(sender) is { } group)
        {
            // 結び付きが値を写す順に頼らず、つまみの値を入れてから書く。
            group.Volume = (float)slider.Value;
            group.CommitVolume();
        }
    }

    private void OnBoxLostFocus(object sender, RoutedEventArgs e) => CommitBox(sender);

    private void OnBoxKey(object sender, KeyEventArgs e)
    {
        if (e.Key == Key.Enter)
        {
            CommitBox(sender);
        }
    }

    // 欄は、フォーカスが外れたときと Enter で 1 回だけ書く。断られた名前と、数として読めない文字は、今の値へ戻す。
    private void CommitBox(object sender)
    {
        if (Model is not { } model || sender is not TextBox box)
        {
            return;
        }
        var text = box.Text;
        switch (box.DataContext)
        {
            case AudioMixerSnapshotRow row when text != row.Name:
                model.RenameSnapshot(row.FileId, text);
                break;
            case AudioMixerExposedRow row when text != row.Name:
                model.RenameExposedVolume(row.Index, text);
                break;
            case AudioMixerGroupViewModel group when Equals(box.Tag, "Volume"):
                if (float.TryParse(text, NumberStyles.Float, CultureInfo.InvariantCulture, out var volume))
                {
                    group.Volume = volume;
                    group.CommitVolume();
                }
                break;
            case AudioMixerGroupViewModel group when text != group.Name:
                model.RenameGroup(group.FileId, text);
                break;
        }
        box.GetBindingExpression(TextBox.TextProperty)?.UpdateTarget();
    }
}

/// <summary>グループの木の深さを、行の左の余白にする。</summary>
public sealed class DepthIndentConverter : IValueConverter
{
    private const double IndentPerDepth = 12;

    public object Convert(object value, Type targetType, object parameter, CultureInfo culture)
    {
        return new Thickness(value is int depth ? depth * IndentPerDepth : 0, 1, 0, 1);
    }

    public object ConvertBack(object value, Type targetType, object parameter, CultureInfo culture) => Binding.DoNothing;
}

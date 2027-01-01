using System.Globalization;
using System.Windows;
using System.Windows.Automation;
using System.Windows.Controls;
using System.Windows.Controls.Primitives;
using System.Windows.Input;
using SDEngine.Editor.Core.Assets;
using SDEngine.Editor.Core.AudioMixer;

namespace SDEngine.Editor.AudioMixer;

/// <summary>Audio Mixer のパネルの、グループ 1 つの加工の並び。DataContext は <see cref="AudioMixerGroupViewModel"/>。</summary>
public partial class AudioMixerEffectList : UserControl
{
    public AudioMixerEffectList()
    {
        InitializeComponent();
    }

    private static T? Row<T>(object sender) where T : class => (sender as FrameworkElement)?.DataContext as T;

    private void OnAddEffect(object sender, RoutedEventArgs e)
    {
        if (sender is not Button button || Row<AudioMixerGroupViewModel>(sender) is not { } group)
        {
            return;
        }
        var menu = new ContextMenu { PlacementTarget = button, Placement = PlacementMode.Bottom };
        foreach (var type in AudioMixerEffectTypes.All)
        {
            var item = new MenuItem { Header = type.Name };
            AutomationProperties.SetAutomationId(item, $"AudioMixer.Group.{group.FileId}.AddEffect.{type.Name}");
            item.Click += (_, _) => group.AddEffect(type.Name);
            menu.Items.Add(item);
        }
        menu.IsOpen = true;
    }

    private void OnRemove(object sender, RoutedEventArgs e) => Row<AudioMixerEffectViewModel>(sender)?.Remove();

    private void OnMoveUp(object sender, RoutedEventArgs e) => Row<AudioMixerEffectViewModel>(sender)?.MoveUp();

    private void OnMoveDown(object sender, RoutedEventArgs e) => Row<AudioMixerEffectViewModel>(sender)?.MoveDown();

    private void OnExpose(object sender, RoutedEventArgs e) => Row<AudioMixerParameterViewModel>(sender)?.Expose();

    private void OnBoxLostFocus(object sender, RoutedEventArgs e) => CommitBox(sender);

    private void OnBoxKey(object sender, KeyEventArgs e)
    {
        if (e.Key == Key.Enter)
        {
            CommitBox(sender);
        }
    }

    // 打っている途中は書かない。フォーカスの無い欄の変更（UI Automation の値の設定）は、確定が来ないので、すぐ書く。
    private void OnBoxTextChanged(object sender, TextChangedEventArgs e)
    {
        if (sender is TextBox { IsKeyboardFocusWithin: false })
        {
            CommitBox(sender);
        }
    }

    // 欄は、フォーカスが外れたときと Enter で 1 回だけ書く。数として読めない文字は、今の値へ戻す。
    private static void CommitBox(object sender)
    {
        if (sender is not TextBox box || Row<AudioMixerParameterViewModel>(sender) is not { } parameter)
        {
            return;
        }
        if (double.TryParse(box.Text, NumberStyles.Float, CultureInfo.InvariantCulture, out var value))
        {
            parameter.Value = value;
            parameter.Commit();
        }
        box.GetBindingExpression(TextBox.TextProperty)?.UpdateTarget();
    }
}

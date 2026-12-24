using System.Windows;
using System.Windows.Controls;
using System.Windows.Input;
using System.Windows.Media;

namespace Modesty6Manager;

/// A message or a question in the app's own look (Windows' message boxes don't match it). Enter: yes, Esc: no.
public static class Dialog
{
    public static bool Show(Window owner, string text, string yes, string no = null)
    {
        Brush B(string k) => (Brush)Application.Current.FindResource(k);
        var w = new Window
        {
            WindowStyle = WindowStyle.None, AllowsTransparency = true, Background = Brushes.Transparent, ShowInTaskbar = false,
            SizeToContent = SizeToContent.Height, Width = 460, ResizeMode = ResizeMode.NoResize, Title = "Modesty 6", Foreground = B("Text"), FontFamily = new FontFamily("Segoe UI"),
            WindowStartupLocation = owner is { IsVisible: true } ? WindowStartupLocation.CenterOwner : WindowStartupLocation.CenterScreen,
        };
        if (owner is { IsVisible: true }) w.Owner = owner;
        var answer = false;
        var row = new StackPanel { Orientation = Orientation.Horizontal, HorizontalAlignment = HorizontalAlignment.Right, Margin = new Thickness(0, 22, 0, 0) };
        if (no != null)
        {
            var n = new Button { Content = no, IsCancel = true };
            n.Click += (_, _) => w.Close();
            row.Children.Add(n);
        }
        var y = new Button { Content = yes, IsDefault = true, IsCancel = no == null, Margin = new Thickness(0), Style = (Style)Application.Current.FindResource("Primary") };
        y.Click += (_, _) => { answer = true; w.Close(); };
        row.Children.Add(y);
        w.Content = new Border
        {
            Background = B("Card"), BorderBrush = B("Line"), BorderThickness = new Thickness(1), CornerRadius = new CornerRadius(14), Padding = new Thickness(26, 24, 26, 22),
            Child = new StackPanel { Children = { new TextBlock { Text = text, TextWrapping = TextWrapping.Wrap, FontSize = 14.5, LineHeight = 22 }, row } },
        };
        w.MouseLeftButtonDown += (_, e) => { if (e.ButtonState == MouseButtonState.Pressed) w.DragMove(); };
        w.Loaded += (_, _) => y.Focus();
        w.ShowDialog();
        return answer;
    }
}

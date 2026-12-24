using System.Windows;

namespace Modesty6Manager;

public partial class App : Application
{
    protected override void OnStartup(StartupEventArgs e)
    {
        Core.Updater.CleanupOldExe();
        DispatcherUnhandledException += (_, ex) =>
        {
            MessageBox.Show(ex.Exception.Message, "Modesty 6 Manager", MessageBoxButton.OK, MessageBoxImage.Warning);
            ex.Handled = true;
        };
        base.OnStartup(e);
        var w = new MainWindow();
        MainWindow = w;
        w.Show();
        var i = Array.IndexOf(e.Args, "--shots");  // the build's own check: pictures of every page into a folder, then it closes
        if (i >= 0 && i + 1 < e.Args.Length) w.Shots(e.Args[i + 1]);
    }
}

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
        MainWindow = new MainWindow();
        MainWindow.Show();
    }
}

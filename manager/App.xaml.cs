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
        if (e.Args.Any(a => a.Equals("--call", StringComparison.OrdinalIgnoreCase)))
        {
            // only one call window at a time
            _callMutex = new System.Threading.Mutex(true, "Modesty6Call", out var first);
            if (!first) { Shutdown(); return; }
            ShutdownMode = ShutdownMode.OnMainWindowClose;
            MainWindow = new Call.CallWindow();
        }
        else
        {
            MainWindow = new MainWindow();
        }
        MainWindow.Show();
    }
    static System.Threading.Mutex _callMutex;
}

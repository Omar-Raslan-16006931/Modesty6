using System.IO;
using System.Windows;
using System.Windows.Media;
using System.Windows.Media.Imaging;
using System.Windows.Threading;
using Modesty6Manager.Core;

namespace Modesty6Manager;

/// Used by the build on GitHub only: opens every page and state, saves pictures and checks what the home page says.
public partial class MainWindow
{
    public async void Shots(string dir)
    {
        var log = new List<string>();
        try
        {
            Directory.CreateDirectory(dir);
            Width = 1060; Height = 720;
            async Task Snap(string name, FrameworkElement what = null)
            {
                await Task.Delay(700);
                await Dispatcher.InvokeAsync(() => { }, DispatcherPriority.ApplicationIdle);
                what ??= (FrameworkElement)Content;
                var bmp = new RenderTargetBitmap((int)(what.ActualWidth * 1.5), (int)(what.ActualHeight * 1.5), 144, 144, PixelFormats.Pbgra32);
                var v = new DrawingVisual();
                using (var c = v.RenderOpen())
                {
                    c.DrawRectangle(Background, null, new Rect(0, 0, what.ActualWidth, what.ActualHeight));
                    c.DrawRectangle(new VisualBrush(what) { Stretch = Stretch.None, AlignmentX = AlignmentX.Left, AlignmentY = AlignmentY.Top }, null, new Rect(0, 0, what.ActualWidth, what.ActualHeight));
                }
                bmp.Render(v);
                var enc = new PngBitmapEncoder();
                enc.Frames.Add(BitmapFrame.Create(bmp));
                using var f = File.Create(Path.Combine(dir, name + ".png"));
                enc.Save(f);
            }
            var data = Path.Combine(Mods, "Modesty6");
            var asi = Path.Combine(Mods, "Modesty6.asi");
            void State(string version)  // a mod from before 6.17: only version.txt says what it is
            {
                Directory.CreateDirectory(data);
                File.WriteAllText(asi, "old");
                File.WriteAllText(Path.Combine(data, "version.txt"), version);
                RefreshAll();
            }
            void Note(string what) => log.Add($"{what}: {HeroTitle.Text} | button {PlayText.Text} | {ModStatus.Text} | row button {(InstallModBtn.Visibility == Visibility.Visible ? InstallModBtn.Content : "none")} | {UpdateText.Text}");

            for (var i = 0; i < 40 && _checking; i++) await Task.Delay(500);
            await Task.Delay(1500);
            Note("start"); await Snap("home-install");
            Installer.InstallMod(Mods);
            Installer.InstallBundledViceHook(Mods);
            File.WriteAllText(Path.Combine(Directory.GetParent(Mods)!.FullName, "vodka-launcher.exe"), "");
            RefreshAll(); Note("same"); await Snap("home");
            var t = new DispatcherTimer { Interval = TimeSpan.FromSeconds(1) };
            t.Tick += async (_, _) => { t.Stop(); var d = OwnedWindows[0]; await Snap("question", (FrameworkElement)d.Content); d.Close(); };
            t.Start(); Dialog.Show(this, "Turn off this mod? Nothing is deleted.", "Turn off", "Cancel");
            State("99.0.0"); Note("newer"); 
            State("6.16.0"); Note("older"); await Snap("home-update");
            FinishUpdate(); Note("after its own update");
            _update = new Release("v99.1.0", "", new(), "");
            UpdateState($"99.1.0 is out. You have {Installer.ModVersionBundled}", "Gold", "Check now"); Note("new one on GitHub"); await Snap("home-out");
            _update = null; UpdateState($"You have the latest version, {Installer.ModVersionBundled}", "Good", "Check now");
            var pages = new[] { PageSettings, PageOutfits, PageMods, PageSaves };
            foreach (var r in Descendants<System.Windows.Controls.RadioButton>(this).Where(r => r.Tag is string t && pages.Any(p => p.Name == "Page" + t)).ToList())
            {
                r.IsChecked = true;
                await Snap(((string)r.Tag).ToLowerInvariant());
                await Snap(((string)r.Tag).ToLowerInvariant() + "-full", Pages);
            }
        }
        catch (Exception ex) { log.Add("FAILED " + ex); }
        File.WriteAllLines(Path.Combine(dir, "log.txt"), log);
        Application.Current.Shutdown();
    }
    static IEnumerable<T> Descendants<T>(DependencyObject o) where T : DependencyObject
    {
        for (var i = 0; i < VisualTreeHelper.GetChildrenCount(o); i++)
        {
            var c = VisualTreeHelper.GetChild(o, i);
            if (c is T t) yield return t;
            foreach (var d in Descendants<T>(c)) yield return d;
        }
    }
}

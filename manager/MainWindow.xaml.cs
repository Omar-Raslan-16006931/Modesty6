using System.Diagnostics;
using System.IO;
using System.Text.Json;
using System.Windows;
using System.Windows.Controls;
using System.Windows.Media;
using Modesty6Manager.Core;

namespace Modesty6Manager;

public record OutfitRow(string Key, string Npc, string Source, string Look);

public partial class MainWindow : Window
{
    class Settings { public string ModsFolder { get; set; } public bool AutoUpdate { get; set; } = true; }
    Settings _cfg = new();
    static string CfgPath => Path.Combine(Paths.AppData, "settings.json");
    Release _update;

    string Mods => (FolderBox.SelectedItem as ModsFolder)?.Path;
    string IniPath => Mods == null ? null : Path.Combine(Mods, "Modesty6.ini");

    public MainWindow()
    {
        InitializeComponent();
        LoadCfg();
        VersionText.Text = $"v{Installer.ModVersionBundled}";
        AboutVersion.Text = $"Modesty 6 Manager v{Installer.ModVersionBundled}";
        AutoUpdate.IsChecked = _cfg.AutoUpdate;
        FillFolders();
        Loaded += async (_, _) => { if (_cfg.AutoUpdate) await CheckUpdates(false); };
    }

    // ---------------------------------------------------------------- settings file of the Manager
    void LoadCfg()
    {
        try { if (File.Exists(CfgPath)) _cfg = JsonSerializer.Deserialize<Settings>(File.ReadAllText(CfgPath)) ?? new(); } catch { }
    }
    void SaveCfg()
    {
        try { File.WriteAllText(CfgPath, JsonSerializer.Serialize(_cfg)); } catch { }
    }

    // ---------------------------------------------------------------- helpers
    void Status(string s) => StatusText.Text = s;
    IProgress<double> ShowProgress()
    {
        Progress.Visibility = Visibility.Visible;
        Progress.Value = 0;
        return new Progress<double>(v => Progress.Value = v);
    }
    void HideProgress() => Progress.Visibility = Visibility.Collapsed;
    static void Open(string path) { try { Process.Start(new ProcessStartInfo(path) { UseShellExecute = true }); } catch { } }
    bool Ask(string q) => MessageBox.Show(this, q, "Modesty 6 Manager", MessageBoxButton.YesNo, MessageBoxImage.Question) == MessageBoxResult.Yes;
    void Warn(string s) => MessageBox.Show(this, s, "Modesty 6 Manager", MessageBoxButton.OK, MessageBoxImage.Warning);
    bool NeedFolder() { if (Mods != null) return true; Warn("Pick your mods folder on the Home page first."); return false; }
    bool GameClosed()
    {
        if (!Installer.GameRunning()) return true;
        Warn("Close the game first (it keeps the mod files open).");
        return false;
    }
    void Dot(System.Windows.Shapes.Ellipse e, string key) => e.Fill = (Brush)FindResource(key);

    // ---------------------------------------------------------------- navigation
    void Nav_Checked(object sender, RoutedEventArgs e)
    {
        if (PageHome == null) return;
        var tag = (string)((RadioButton)sender).Tag;
        foreach (var p in new FrameworkElement[] { PageHome, PageSettings, PageOutfits, PageMods, PageSaves, PageAbout })
            p.Visibility = (string)p.Name == "Page" + tag ? Visibility.Visible : Visibility.Collapsed;
        RefreshAll();
    }

    // ---------------------------------------------------------------- folders
    void FillFolders()
    {
        var list = Paths.FindModsFolders();
        if (!string.IsNullOrEmpty(_cfg.ModsFolder) && !list.Any(f => f.Path.Equals(_cfg.ModsFolder, StringComparison.OrdinalIgnoreCase)))
            list.Insert(0, new ModsFolder("Custom", _cfg.ModsFolder));
        FolderBox.ItemsSource = list;
        var pick = list.FirstOrDefault(f => f.Path.Equals(_cfg.ModsFolder ?? "", StringComparison.OrdinalIgnoreCase))
                   ?? list.FirstOrDefault(f => Directory.Exists(f.Path)) ?? list.FirstOrDefault();
        FolderBox.SelectedItem = pick;
        if (pick == null) Status("No mods folder found: run your layer (VODKA…) once, or use Browse.");
    }
    void FolderBox_SelectionChanged(object sender, SelectionChangedEventArgs e)
    {
        if (Mods == null) return;
        _cfg.ModsFolder = Mods;
        SaveCfg();
        RefreshAll();
    }
    void Browse_Click(object sender, RoutedEventArgs e)
    {
        var dlg = new Microsoft.Win32.OpenFolderDialog { Title = "Pick your layer's mods folder" };
        if (dlg.ShowDialog(this) != true) return;
        _cfg.ModsFolder = dlg.FolderName;
        SaveCfg();
        FillFolders();
    }
    void OpenMods_Click(object sender, RoutedEventArgs e) { if (NeedFolder()) { Directory.CreateDirectory(Mods); Open(Mods); } }

    // ---------------------------------------------------------------- refresh
    void RefreshAll()
    {
        if (Mods == null) return;
        RefreshHome();
        if (PageSettings.Visibility == Visibility.Visible) LoadSettings();
        if (PageOutfits.Visibility == Visibility.Visible) LoadOutfits();
        if (PageMods.Visibility == Visibility.Visible) ModList.ItemsSource = Installer.ListMods(Mods);
        if (PageSaves.Visibility == Visibility.Visible) LoadSaves();
    }
    void Refresh_Click(object sender, RoutedEventArgs e) => RefreshAll();

    void RefreshHome()
    {
        var installed = Installer.ModVersionInstalled(Mods);
        var bundled = Installer.ModVersionBundled;
        if (installed == null)
        {
            ModStatus.Text = $"Not installed. This Manager has v{bundled}.";
            InstallModBtn.Content = "Install";
            Dot(ModDot, "Dim");
        }
        else if (installed != bundled)
        {
            ModStatus.Text = $"Installed: v{installed}. Update to v{bundled}.";
            InstallModBtn.Content = "Update";
            Dot(ModDot, "Gold");
        }
        else
        {
            ModStatus.Text = $"Installed: v{installed} (up to date).";
            InstallModBtn.Content = "Reinstall";
            Dot(ModDot, "Good");
        }
        UninstallModBtn.IsEnabled = installed != null;

        var hook = Installer.ViceHookVersion(Mods);
        if (hook == null)
        {
            HookStatus.Text = "Not installed. Modesty 6 needs it to run.";
            Dot(HookDot, "Bad");
        }
        else
        {
            var missions = Installer.ViceHookHasMissions(hook) ? "mission skip & replay: yes" : "too old for mission replay";
            HookStatus.Text = $"Installed: {hook} · {missions}. Recommended: {Installer.RecommendedViceHook}.";
            Dot(HookDot, Installer.ViceHookHasMissions(hook) ? "Good" : "Gold");
        }
        PlayBtn.IsEnabled = Paths.FindLauncher(Mods) != null;
    }

    // ---------------------------------------------------------------- Modesty 6
    void InstallMod_Click(object sender, RoutedEventArgs e)
    {
        if (!NeedFolder() || !GameClosed()) return;
        try
        {
            Installer.InstallMod(Mods);
            Status($"Modesty 6 v{Installer.ModVersionBundled} installed in {Mods}");
            if (Installer.ViceHookVersion(Mods) == null && Ask("Modesty 6 needs ViceHook. Download the recommended ViceHook from its official GitHub now?"))
                HookRec_Click(sender, e);
        }
        catch (Exception ex) { Warn("Couldn't install: " + ex.Message); }
        RefreshAll();
    }
    void UninstallMod_Click(object sender, RoutedEventArgs e)
    {
        if (!NeedFolder() || !GameClosed()) return;
        if (!Ask("Uninstall Modesty 6? Your settings and saved outfits stay (Modesty6.ini).")) return;
        try { Installer.UninstallMod(Mods, false); Status("Modesty 6 uninstalled"); }
        catch (Exception ex) { Warn("Couldn't uninstall: " + ex.Message); }
        RefreshAll();
    }

    // ---------------------------------------------------------------- ViceHook
    async Task InstallHook(bool latest)
    {
        if (!NeedFolder() || !GameClosed()) return;
        var what = latest ? "the latest ViceHook" : $"ViceHook {Installer.RecommendedViceHook} (tested on VODKA)";
        if (!Ask($"Download {what} from github.com/{Installer.ViceHookRepo} and put ViceHook.dll in your mods folder? Your current one is backed up.")) return;
        try
        {
            Status("Downloading ViceHook…");
            var tag = await Installer.InstallViceHookAsync(Mods, latest, ShowProgress());
            Status($"ViceHook {tag} installed");
        }
        catch (Exception ex) { Warn("Couldn't install ViceHook: " + ex.Message); Status("ViceHook not changed"); }
        HideProgress();
        RefreshAll();
    }
    async void HookRec_Click(object sender, RoutedEventArgs e) => await InstallHook(false);
    async void HookLatest_Click(object sender, RoutedEventArgs e) => await InstallHook(true);
    void HookRestore_Click(object sender, RoutedEventArgs e)
    {
        if (!NeedFolder() || !GameClosed()) return;
        var r = Installer.RestoreViceHook(Mods);
        Status(r == null ? "No ViceHook backup to put back" : $"Put back {r}");
        RefreshAll();
    }

    // ---------------------------------------------------------------- Play
    void Play_Click(object sender, RoutedEventArgs e)
    {
        if (!NeedFolder()) return;
        var l = Paths.FindLauncher(Mods);
        if (l == null) { Warn("Couldn't find your layer's launcher next to the mods folder."); return; }
        if (Installer.ModVersionInstalled(Mods) is { } v && v != Installer.ModVersionBundled &&
            Ask($"Modesty 6 v{v} is installed but this Manager has v{Installer.ModVersionBundled}. Update it before playing?"))
            InstallMod_Click(sender, e);
        Process.Start(new ProcessStartInfo(l) { UseShellExecute = true, WorkingDirectory = Path.GetDirectoryName(l) });
        Status("Starting the game…");
    }

    // ---------------------------------------------------------------- Settings page
    void LoadSettings()
    {
        var i = new Ini(IniPath);
        SetOn.IsChecked = i.GetBool("modesty.on", true);
        SetAuto.IsChecked = i.GetBool("modesty.auto", true);
        SetPlayer.IsChecked = i.GetBool("modesty.player", true);
        SetRange.SelectedIndex = Math.Clamp(i.GetInt("modesty.range", 1), 0, 2);
        SetKey.SelectedIndex = Math.Clamp(i.GetInt("menu.key", 0), 0, 6);
        SetSide.SelectedIndex = Math.Clamp(i.GetInt("menu.side", 0), 0, 1);
        SetAutoTp.IsChecked = i.GetBool("tp.auto", false);
        SetGod.IsChecked = i.GetBool("player.god", false);
        SetWanted.IsChecked = i.GetBool("player.neverwanted", false);
        SetHud.IsChecked = i.GetBool("menu.hud", true);
    }
    void SaveSettings_Click(object sender, RoutedEventArgs e)
    {
        if (!NeedFolder()) return;
        if (Installer.GameRunning() && !Ask("The game is running: it may write its own settings over these when it closes. Save anyway?")) return;
        var i = new Ini(IniPath);
        i.Set("modesty.on", SetOn.IsChecked == true);
        i.Set("modesty.auto", SetAuto.IsChecked == true);
        i.Set("modesty.player", SetPlayer.IsChecked == true);
        i.Set("modesty.range", SetRange.SelectedIndex);
        i.Set("menu.key", SetKey.SelectedIndex);
        i.Set("menu.side", SetSide.SelectedIndex);
        i.Set("tp.auto", SetAutoTp.IsChecked == true);
        i.Set("player.god", SetGod.IsChecked == true);
        i.Set("player.neverwanted", SetWanted.IsChecked == true);
        i.Set("menu.hud", SetHud.IsChecked == true);
        i.Save();
        Status("Settings saved");
    }
    void ResetSettings_Click(object sender, RoutedEventArgs e)
    {
        if (!NeedFolder() || !Ask("Reset every setting to its default? Saved outfits stay.")) return;
        var i = new Ini(IniPath);
        foreach (var k in new[] { "modesty.on", "modesty.auto", "modesty.player", "modesty.range", "menu.key", "menu.side", "tp.auto", "player.god", "player.neverwanted", "menu.hud" })
            i.Remove(k);
        i.Save();
        LoadSettings();
        Status("Settings reset");
    }

    // ---------------------------------------------------------------- Outfits page
    void LoadOutfits()
    {
        var rows = new List<OutfitRow>();
        foreach (var kv in new Ini(IniPath).WithPrefix("outfit."))
        {
            var hex = kv.Key["outfit.".Length..];
            var p = kv.Value.Split(':');
            string Name(string h) => ulong.TryParse(h, System.Globalization.NumberStyles.HexNumber, null, out var k) ? ModelNames.Name(k) : h;
            rows.Add(new OutfitRow(kv.Key, Name(hex), p.Length > 0 ? Name(p[0]) : "?", p.Length > 1 ? (int.TryParse(p[1], out var l) ? (l + 1).ToString() : p[1]) : "?"));
        }
        OutfitList.ItemsSource = rows.OrderBy(r => r.Npc).ToList();
    }
    void RemoveOutfit_Click(object sender, RoutedEventArgs e)
    {
        var sel = OutfitList.SelectedItems.Cast<OutfitRow>().ToList();
        if (sel.Count == 0 || !NeedFolder()) return;
        var i = new Ini(IniPath);
        foreach (var r in sel) i.Remove(r.Key);
        i.Save();
        LoadOutfits();
        Status($"Removed {sel.Count} saved outfit(s)");
    }
    void ClearOutfits_Click(object sender, RoutedEventArgs e)
    {
        if (!NeedFolder() || !Ask("Remove every saved outfit?")) return;
        var i = new Ini(IniPath);
        foreach (var kv in i.WithPrefix("outfit.")) i.Remove(kv.Key);
        i.Save();
        LoadOutfits();
        Status("Saved outfits cleared");
    }

    // ---------------------------------------------------------------- Mods page
    void ToggleMod_Click(object sender, RoutedEventArgs e)
    {
        if (ModList.SelectedItem is not ModFile m || !NeedFolder() || !GameClosed()) return;
        if (m.Enabled && m.Kind == "Script hook" && !Ask("Turning ViceHook off turns off every plugin, Modesty 6 too. Continue?")) return;
        try { Installer.Toggle(Mods, m); Status($"{m.Name} turned {(m.Enabled ? "off" : "on")}"); }
        catch (Exception ex) { Warn(ex.Message); }
        ModList.ItemsSource = Installer.ListMods(Mods);
        RefreshHome();
    }
    void OpenLog(string name)
    {
        if (!NeedFolder()) return;
        var p = Path.Combine(Mods, name);
        if (File.Exists(p)) Open(p); else Status(name + " isn't there yet (play once)");
    }
    void OpenModLog_Click(object sender, RoutedEventArgs e) => OpenLog("Modesty6.log");
    void OpenHookLog_Click(object sender, RoutedEventArgs e) => OpenLog("ViceHook.log");

    // ---------------------------------------------------------------- Saves page
    string DataDir => Mods == null ? null : Saves.DataDir(Mods);
    void LoadSaves()
    {
        var d = DataDir;
        SavesInfo.Text = d == null
            ? "Couldn't find your layer's data folder (where saves live). Play once, then come back."
            : $"Saves live in {d}. Mission Replay backs them up by itself; you can also back up here. Restore with the game closed.";
        SaveList.ItemsSource = d == null ? null : Saves.List(d);
    }
    void BackupNow_Click(object sender, RoutedEventArgs e)
    {
        if (DataDir == null) { Warn("No data folder found."); return; }
        try { var b = Saves.BackupNow(DataDir); Status($"Backed up {b.Files} files"); }
        catch (Exception ex) { Warn("Couldn't back up: " + ex.Message); }
        LoadSaves();
    }
    void Restore_Click(object sender, RoutedEventArgs e)
    {
        if (SaveList.SelectedItem is not SaveBackup b || DataDir == null || !GameClosed()) return;
        if (!Ask($"Put back the saves from {b.When:yyyy-MM-dd HH:mm}? Your current saves are backed up first.")) return;
        try { Saves.Restore(DataDir, b); Status("Saves restored"); }
        catch (Exception ex) { Warn("Couldn't restore: " + ex.Message); }
        LoadSaves();
    }
    void OpenBackups_Click(object sender, RoutedEventArgs e)
    {
        if (DataDir == null) return;
        var r = Saves.BackupRoot(DataDir);
        Directory.CreateDirectory(r);
        Open(r);
    }

    // ---------------------------------------------------------------- Updates
    async Task CheckUpdates(bool loud)
    {
        Status("Checking for updates…");
        _update = await Updater.CheckAsync();
        if (_update != null)
        {
            UpdateText.Text = $"Modesty 6 {_update.Tag} is out (you have v{Installer.ModVersionBundled}).";
            UpdateBar.Visibility = Visibility.Visible;
            Status("Update available");
        }
        else
        {
            Status(loud ? "You have the latest version" : "Ready");
            if (loud) MessageBox.Show(this, $"You have the latest version (v{Installer.ModVersionBundled}).", "Modesty 6 Manager");
        }
    }
    async void CheckUpdates_Click(object sender, RoutedEventArgs e) => await CheckUpdates(true);
    async void UpdateNow_Click(object sender, RoutedEventArgs e)
    {
        if (_update == null) return;
        try
        {
            Status("Downloading the update…");
            await Updater.ApplyAsync(_update, ShowProgress());
        }
        catch (Exception ex) { Warn("Update failed: " + ex.Message); HideProgress(); }
    }
    void AutoUpdate_Click(object sender, RoutedEventArgs e) { _cfg.AutoUpdate = AutoUpdate.IsChecked == true; SaveCfg(); }
    void GitHub_Click(object sender, RoutedEventArgs e) => Open($"https://github.com/{Updater.Repo}");
}

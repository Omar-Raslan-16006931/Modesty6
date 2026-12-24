using System.Diagnostics;
using System.IO;
using System.Text.Json;
using System.Windows;
using System.Windows.Controls;
using System.Windows.Media;
using System.Windows.Media.Animation;
using Modesty6Manager.Core;

namespace Modesty6Manager;

public record OutfitRow(string Key, string Npc, string Detail);
public record KeyBind(string Ini, string Label, string Shown);

public partial class MainWindow : Window
{
    class Settings { public string ModsFolder { get; set; } public bool AutoUpdate { get; set; } = true; }
    Settings _cfg = new();
    static string CfgPath => Path.Combine(Paths.AppData, "settings.json");
    Release _update;

    string _mods;
    string Mods => _mods;
    bool _loading;
    string IniPath => Mods == null ? null : Path.Combine(Mods, "Modesty6.ini");

    public MainWindow()
    {
        InitializeComponent();
        LoadCfg();
        VersionText.Text = "version " + Installer.ModVersionBundled;
        AutoUpdate.IsChecked = _cfg.AutoUpdate;
        FillFolders();
        Loaded += async (_, _) =>
        {
            AnimatePage();
            FinishUpdate();
            if (_cfg.AutoUpdate) await CheckUpdates();
        };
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
    bool Ask(string q, string yes = "Yes", string no = "No") => Dialog.Show(this, q, yes, no);
    void Warn(string s) => Dialog.Show(this, s, "OK");
    bool NeedFolder() { if (Mods != null) return true; Warn("Pick your mods folder on the Home page first."); return false; }
    bool GameClosed()
    {
        if (!Installer.GameRunning()) return true;
        Warn("GTA VI is still running. Close the game (wait a few seconds after it closes), then try again.");
        return false;
    }
    void Dot(System.Windows.Shapes.Ellipse e, string key) => e.Fill = (Brush)FindResource(key);

    // ---------------------------------------------------------------- navigation
    void Nav_Checked(object sender, RoutedEventArgs e)
    {
        if (PageHome == null) return;
        var tag = (string)((RadioButton)sender).Tag;
        foreach (var p in new FrameworkElement[] { PageHome, PageSettings, PageOutfits, PageMods, PageSaves })
            p.Visibility = (string)p.Name == "Page" + tag ? Visibility.Visible : Visibility.Collapsed;
        RefreshAll();
        AnimatePage();
    }
    void AnimatePage()
    {
        var ease = new CubicEase { EasingMode = EasingMode.EaseOut };
        Pages.BeginAnimation(OpacityProperty, new DoubleAnimation(0, 1, TimeSpan.FromMilliseconds(220)) { EasingFunction = ease });
        PagesShift.BeginAnimation(TranslateTransform.YProperty, new DoubleAnimation(14, 0, TimeSpan.FromMilliseconds(260)) { EasingFunction = ease });
    }
    void Min_Click(object sender, RoutedEventArgs e) => WindowState = WindowState.Minimized;
    void Close_Click(object sender, RoutedEventArgs e) => Close();

    // ---------------------------------------------------------------- folders
    void FillFolders()
    {
        var list = Paths.FindModsFolders();
        _mods = !string.IsNullOrEmpty(_cfg.ModsFolder) ? _cfg.ModsFolder
              : (list.FirstOrDefault(f => Directory.Exists(f.Path)) ?? list.FirstOrDefault())?.Path;
        FolderText.Text = _mods == null ? "No mods folder found. Run VODKA once, or click Change." : "Mods folder: " + _mods;
        if (_mods == null) Status("No mods folder found: run your layer (VODKA…) once, or click Change.");
        RefreshAll();
    }
    void Browse_Click(object sender, RoutedEventArgs e)
    {
        var dlg = new Microsoft.Win32.OpenFolderDialog { Title = "Pick your layer's mods folder (for VODKA: AppData\\Local\\VODKA\\mods)" };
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
        UninstallModBtn.IsEnabled = Installer.ModVersionInstalled(Mods) != null;
        if (PageSaves.Visibility == Visibility.Visible) LoadSaves();
    }
    void Refresh_Click(object sender, RoutedEventArgs e) => RefreshAll();

    /// -1 the installed mod is older than the one in this app, 0 the same, 1 newer (put there by hand, or by a newer Manager).
    static int CompareMod(string installed)
    {
        if (installed == null) return -1;
        var a = GitHub.ParseTag(installed);
        return a.Major == 0 ? -1 : Math.Sign(a.CompareTo(GitHub.ParseTag(Installer.ModVersionBundled)));
    }

    enum MainAction { None, Install, Update, Download, Play }
    MainAction _main;

    void RefreshHome()
    {
        var installed = Installer.ModVersionInstalled(Mods);
        var bundled = Installer.ModVersionBundled;
        var cmp = CompareMod(installed);
        var next = _update?.Tag.TrimStart('v');  // a newer version on GitHub: then the whole page says "update", not just one row
        InstallModBtn.Visibility = cmp == 0 && next == null ? Visibility.Visible : Visibility.Collapsed;  // the big button installs and updates; an older one is never offered
        InstallModBtn.Content = "Reinstall";
        ModStatus.Text = installed == null ? "Not installed"
                       : next != null ? $"{installed} installed, {next} is out"
                       : cmp < 0 ? $"You have {installed}, {bundled} is ready to go in"
                       : cmp > 0 ? $"{installed} installed. It's newer than this app, so there's nothing to do"
                       : $"{installed} installed, up to date";
        Dot(ModDot, installed == null ? "Bad" : cmp < 0 || next != null ? "Gold" : "Good");

        var hook = Installer.ViceHookVersion(Mods);
        var hookOk = !Installer.ViceHookNeedsReplacing(hook);  // the same rule the update uses, so "Update" always goes away after it
        HookStatus.Text = hook == null ? "Not installed. Mods can't run without it" : hookOk ? $"{hook} installed. A separate mod with its own version number" : $"{hook} doesn't work with this mod";
        HookRecBtn.Content = hook == null ? "Install" : hookOk ? "Reinstall" : "Update";
        Dot(HookDot, hook == null ? "Bad" : hookOk ? "Good" : "Gold");

        var canPlay = Paths.FindLauncher(Mods) != null;
        _main = next != null ? MainAction.Download : installed == null || hook == null ? MainAction.Install : cmp < 0 || !hookOk ? MainAction.Update : canPlay ? MainAction.Play : MainAction.None;
        HeroTitle.Text = _main switch { MainAction.Install => "Let's set it up", MainAction.Update => "Update ready", MainAction.Download => $"Update to {next}", _ => "Ready to play" };
        HeroText.Text = _main switch
        {
            MainAction.Install => "One click puts in Modesty 6 and everything it needs.",
            MainAction.Update => "Close the game, then update. It takes a second.",
            MainAction.Download => "Close the game, then update. The app and the mod update together.",
            MainAction.Play => "Press " + MenuKeyName() + " in game to open the menu.",
            _ => "Start the game from your launcher. Press " + MenuKeyName() + " in game to open the menu.",
        };
        PlayText.Text = _main switch { MainAction.Install => "Install", MainAction.Update or MainAction.Download => "Update", _ => "Play" };
        PlayIcon.Text = _main is MainAction.Install or MainAction.Update or MainAction.Download ? "\uE896" : "\uE768";
        PlayBtn.IsEnabled = _main != MainAction.None && !_downloading;
        UpdateBtn.Visibility = next != null ? Visibility.Collapsed : Visibility.Visible;
        PlayAnywayBtn.Visibility = (_main is MainAction.Update or MainAction.Download) && canPlay && !_downloading ? Visibility.Visible : Visibility.Collapsed;
        KeyMenuText.Text = MenuKeyName();
    }
    string MenuKeyName() { try { return VkName(CurrentVk(new Ini(IniPath), "menu")); } catch { return "F4"; } }

    void Main_Click(object sender, RoutedEventArgs e)
    {
        if (_main == MainAction.Play) Play_Click(sender, e);
        else if (_main == MainAction.Download) Update_Click(sender, e);
        else InstallMod_Click(sender, e);
    }
    // The picture keeps the card's round corners
    void Hero_SizeChanged(object sender, SizeChangedEventArgs e) =>
        ((FrameworkElement)sender).Clip = new RectangleGeometry(new Rect(e.NewSize), 14, 14);

    // ---------------------------------------------------------------- Modesty 6
    void InstallMod_Click(object sender, RoutedEventArgs e)
    {
        if (!NeedFolder() || !GameClosed()) return;
        try
        {
            Installer.InstallMod(Mods);
            var hook = Installer.ViceHookVersion(Mods);
            if (Installer.ViceHookNeedsReplacing(hook))
            {
                Installer.InstallBundledViceHook(Mods);
                Status(hook == null ? $"Modesty 6 {Installer.ModVersionBundled} and ViceHook {Installer.BundledViceHook} installed"
                                    : $"Modesty 6 {Installer.ModVersionBundled} installed, ViceHook {hook} updated to {Installer.BundledViceHook} (old one in mods\\_backup)");
            }
            else Status($"Modesty 6 {Installer.ModVersionBundled} installed (ViceHook {hook} kept)");
        }
        catch (Exception ex) { Warn("Couldn't install: " + ex.Message); }
        RefreshAll();
    }
    void UninstallMod_Click(object sender, RoutedEventArgs e)
    {
        if (!NeedFolder() || !GameClosed()) return;
        if (!Ask("Remove Modesty 6? Your settings and saved outfits stay.")) return;
        try { Installer.UninstallMod(Mods, false); Status("Modesty 6 uninstalled"); }
        catch (Exception ex) { Warn("Couldn't uninstall: " + ex.Message); }
        RefreshAll();
    }

    // ---------------------------------------------------------------- ViceHook
    async Task InstallHook(bool latest)
    {
        if (!NeedFolder() || !GameClosed()) return;
        if (!latest)
        {
            try { Installer.InstallBundledViceHook(Mods); Status($"ViceHook {Installer.BundledViceHook} installed (no download needed)"); }
            catch (Exception ex) { Warn("Couldn't install ViceHook: " + ex.Message); }
            RefreshAll();
            return;
        }
        if (!Ask($"Download the latest ViceHook from github.com/{Installer.ViceHookRepo}? It may not be tested on VODKA yet. Your current one is backed up.")) return;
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
        Process.Start(new ProcessStartInfo(l) { UseShellExecute = true, WorkingDirectory = Path.GetDirectoryName(l) });
        Status("Starting the game…");
    }

    // ---------------------------------------------------------------- Settings page
    static void SetSeg(Panel p, int i) { var rb = p.Children.OfType<RadioButton>().ToList(); if (rb.Count > 0) rb[Math.Clamp(i, 0, rb.Count - 1)].IsChecked = true; }
    static int GetSeg(Panel p) { var rb = p.Children.OfType<RadioButton>().ToList(); return Math.Max(0, rb.FindIndex(r => r.IsChecked == true)); }

    void LoadSettings()
    {
        _loading = true;
        var i = new Ini(IniPath);
        SetOn.IsChecked = i.GetBool("modesty.on", true);
        SetAuto.IsChecked = i.GetBool("modesty.auto", true);
        SetPlayer.IsChecked = i.GetBool("modesty.player", true);
        SetMix.IsChecked = i.GetBool("modesty.mixall", false);
        SetSeg(SetRange, i.GetInt("modesty.range", 1));
        SetSeg(SetSide, i.GetInt("menu.side", 0));
        SetAutoTp.IsChecked = i.GetBool("tp.auto", false);
        SetGod.IsChecked = i.GetBool("player.god", false);
        SetWanted.IsChecked = i.GetBool("player.neverwanted", false);
        SetHud.IsChecked = i.GetBool("menu.hud", true);
        LoadKeys(i);
        _loading = false;
    }
    void Setting_Changed(object sender, RoutedEventArgs e)
    {
        if (_loading || !NeedFolder()) return;
        var i = new Ini(IniPath);
        i.Set("modesty.on", SetOn.IsChecked == true);
        i.Set("modesty.auto", SetAuto.IsChecked == true);
        i.Set("modesty.player", SetPlayer.IsChecked == true);
        i.Set("modesty.mixall", SetMix.IsChecked == true);
        i.Set("modesty.range", GetSeg(SetRange));
        i.Set("menu.side", GetSeg(SetSide));
        i.Set("tp.auto", SetAutoTp.IsChecked == true);
        i.Set("player.god", SetGod.IsChecked == true);
        i.Set("player.neverwanted", SetWanted.IsChecked == true);
        i.Set("menu.hud", SetHud.IsChecked == true);
        i.Save();
        Status(Installer.GameRunning() ? "Saved (restart the game to be sure it uses them)" : "Saved");
    }
    // ---------------------------------------------------------------- keybinds (any key: written as "<name>.vk")
    // the in-game menu's own list, same order (F4, F2, F3, F11, Home, End, Num *)
    static readonly int[] OpenVk = { 0x73, 0x71, 0x72, 0x7A, 0x24, 0x23, 0x6A };
    static readonly int[] PowerVk = { 'X', 'Z', 'G', 'B', 0x14, 'J', 'K', 'L', 'N', 0x05, 0x06, 0 };
    static readonly (string ini, string label)[] Binds =
    {
        ("menu", "Open the mod menu"), ("studio", "Outfit Studio"), ("keys.fly", "Fly"), ("keys.push", "Force push"),
        ("keys.wave", "Shockwave"), ("keys.bolt", "Lightning"), ("keys.time", "Bullet time"), ("keys.boost", "Car nitro"),
    };
    KeyBind _binding;

    static string VkName(int vk)
    {
        switch (vk)
        {
            case 0: return "Off";
            case 1: return "Left click"; case 2: return "Right click"; case 4: return "Middle click";
            case 5: return "Mouse 4"; case 6: return "Mouse 5";
            case 0x14: return "Caps Lock"; case 0x20: return "Space"; case 0x0D: return "Enter"; case 0x09: return "Tab";
        }
        var k = System.Windows.Input.KeyInterop.KeyFromVirtualKey(vk);
        var n = k.ToString();
        if (n.Length == 2 && n[0] == 'D' && char.IsDigit(n[1])) return n[1..];
        return n.Replace("NumPad", "Num ").Replace("Oem", "");
    }
    int CurrentVk(Ini i, string ini)
    {
        if (int.TryParse(i.Get(ini + ".vk"), out var v) && v > 0) return v;
        if (ini == "menu") return OpenVk[Math.Clamp(i.GetInt("menu.openkey", 0), 0, 6)];
        if (ini == "studio") return 0;
        return PowerVk[Math.Clamp(i.GetInt(ini, 11), 0, PowerVk.Length - 1)];
    }
    void LoadKeys(Ini i) =>
        KeyList.ItemsSource = Binds.Select(b => new KeyBind(b.ini, b.label, VkName(CurrentVk(i, b.ini)))).ToList();

    void Bind_Click(object sender, RoutedEventArgs e)
    {
        if (!NeedFolder() || ((FrameworkElement)sender).Tag is not KeyBind b) return;
        _binding = b;
        ((Button)sender).Content = "Press a key…";
        Status("Press any key or mouse button for " + b.Label + " (Esc cancels, Backspace clears it)");
        PreviewKeyDown -= OnBindKey; PreviewMouseDown -= OnBindMouse;
        PreviewKeyDown += OnBindKey;
        Dispatcher.BeginInvoke(() => PreviewMouseDown += OnBindMouse, System.Windows.Threading.DispatcherPriority.Background);
    }
    void FinishBind(int vk, bool clear)
    {
        PreviewKeyDown -= OnBindKey; PreviewMouseDown -= OnBindMouse;
        var b = _binding; _binding = null;
        if (b == null) return;
        var i = new Ini(IniPath);
        if (clear) i.Remove(b.Ini + ".vk");
        else if (vk > 0) i.Set(b.Ini + ".vk", vk);
        i.Save();
        LoadKeys(i);
        RefreshHome();
        Status(clear ? $"{b.Label}: default key" : vk > 0 ? $"{b.Label}: {VkName(vk)}" : "Cancelled");
    }
    void OnBindKey(object sender, System.Windows.Input.KeyEventArgs e)
    {
        e.Handled = true;
        var key = e.Key == System.Windows.Input.Key.System ? e.SystemKey : e.Key;
        if (key == System.Windows.Input.Key.Escape) { FinishBind(0, false); return; }
        if (key == System.Windows.Input.Key.Back) { FinishBind(0, true); return; }
        var vk = System.Windows.Input.KeyInterop.VirtualKeyFromKey(key);
        if (vk is >= 0x74 and <= 0x79)  // F6, for one, unlocks the mouse cursor in the game
        {
            Status("F5 to F10 belong to VODKA itself. Pick another key.");
            return;
        }
        FinishBind(vk, false);
    }
    void OnBindMouse(object sender, System.Windows.Input.MouseButtonEventArgs e)
    {
        int vk = e.ChangedButton switch
        {
            System.Windows.Input.MouseButton.Middle => 4,
            System.Windows.Input.MouseButton.XButton1 => 5,
            System.Windows.Input.MouseButton.XButton2 => 6,
            _ => -1,
        };
        if (vk < 0) return;  // left / right clicks are for the app
        e.Handled = true;
        FinishBind(vk, false);
    }

    void ResetSettings_Click(object sender, RoutedEventArgs e)
    {
        if (!NeedFolder() || !Ask("Reset every setting to its default? Saved outfits stay.")) return;
        var i = new Ini(IniPath);
        foreach (var k in new[] { "modesty.on", "modesty.auto", "modesty.player", "modesty.range", "menu.openkey", "menu.side", "tp.auto", "player.god", "player.neverwanted", "menu.hud",
                                  "menu.vk", "studio.vk", "keys.fly.vk", "keys.push.vk", "keys.wave.vk", "keys.bolt.vk", "keys.time.vk", "keys.boost.vk" })
            i.Remove(k);
        i.Save();
        LoadSettings();
        Status("Settings reset");
    }

    // ---------------------------------------------------------------- Outfits page
    void LoadOutfits()
    {
        var rows = new List<OutfitRow>();
        string Name(string h) => ulong.TryParse(h, System.Globalization.NumberStyles.HexNumber, null, out var k) ? ModelNames.Name(k) : h;
        foreach (var kv in new Ini(IniPath).WithPrefix("outfit."))
        {
            var p = kv.Value.Split(':');
            var src = p.Length > 0 ? Name(p[0]) : "?";
            var look = p.Length > 1 && int.TryParse(p[1], out var l) ? (l + 1).ToString() : "?";
            var npc = Name(kv.Key["outfit.".Length..]);
            rows.Add(new OutfitRow(kv.Key, npc, src == npc ? $"its own look {look}" : $"wears look {look} of {src}"));
        }
        OutfitList.ItemsSource = rows.OrderBy(r => r.Npc).ToList();
        OutfitEmpty.Visibility = rows.Count == 0 ? Visibility.Visible : Visibility.Collapsed;
    }
    void RemoveOutfit_Click(object sender, RoutedEventArgs e)
    {
        if (!NeedFolder() || ((FrameworkElement)sender).Tag is not string key) return;
        var i = new Ini(IniPath);
        i.Remove(key);
        i.Save();
        LoadOutfits();
        Status("Outfit removed");
    }

    // ---------------------------------------------------------------- Mods page
    void ToggleMod_Click(object sender, RoutedEventArgs e)
    {
        if (((FrameworkElement)sender).Tag is not ModFile m || !NeedFolder() || !GameClosed()) { ModList.ItemsSource = Mods == null ? null : Installer.ListMods(Mods); return; }
        if (m.Enabled && m.Kind == "Script hook" && !Ask("Turning ViceHook off turns off every plugin, Modesty 6 too. Continue?")) { ModList.ItemsSource = Installer.ListMods(Mods); return; }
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
            : "Mission Replay and Duplicate back up your saves by themselves. Restore only with the game closed.";
        var list = d == null ? new List<SaveBackup>() : Saves.List(d);
        SaveList.ItemsSource = list;
        SaveEmpty.Visibility = list.Count == 0 ? Visibility.Visible : Visibility.Collapsed;
        var slots = Saves.Slots(d);
        SlotList.ItemsSource = slots;
        SlotEmpty.Visibility = slots.Count == 0 ? Visibility.Visible : Visibility.Collapsed;
        ReplayRefresh();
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
        if (((FrameworkElement)sender).Tag is not SaveBackup b || DataDir == null || !GameClosed()) return;
        if (!Ask($"Put back the saves from {b.When:yyyy-MM-dd HH:mm}? Your current saves are backed up first.")) return;
        try { Saves.Restore(DataDir, b); Status("Saves restored"); }
        catch (Exception ex) { Warn("Couldn't restore: " + ex.Message); }
        LoadSaves();
    }
    void Duplicate_Click(object sender, RoutedEventArgs e)
    {
        if (((FrameworkElement)sender).Tag is not SaveSlot slot || DataDir == null) return;
        if (Installer.GameRunning() && !Ask("The game looks like it's still running. Duplicating now can get overwritten. Continue anyway?")) return;
        try
        {
            Saves.BackupNow(DataDir);
            var to = Saves.Duplicate(DataDir, slot);
            var n = int.Parse(to[4..]) + 1;
            Status($"{slot.Title} copied to Slot {n}.");
        }
        catch (Exception ex) { Warn("Couldn't duplicate: " + ex.Message); }
        LoadSaves();
    }
    // ---------------------------------------------------------------- Story progress (built-in engine)
    readonly StoryEngine _engine = new();
    SaveSlot _storySlot;
    StoryList _story;
    int _chapter = 1;
    bool _busy;

    async Task<bool> EngineReady()
    {
        try { await _engine.StartAsync(new System.Windows.Interop.WindowInteropHelper(this).Handle); return true; }
        catch (Exception ex)
        {
            Warn("The story engine couldn't start: " + ex.Message + "\n\nIt needs Microsoft Edge WebView2 Runtime (already on most Windows 10/11 PCs). Get it from: https://go.microsoft.com/fwlink/p/?LinkId=2124703");
            return false;
        }
    }

    void ReplayRefresh()
    {
        var pend = Saves.ReturnPending;
        ReplayBackBtn.Visibility = pend ? Visibility.Visible : Visibility.Collapsed;
        StoryInfo.Text = pend
            ? "You're in replay mode. Load the newest save in game to play. When you're done, close the game and press Back to my game."
            : "Pick any mission: a save right before it goes into a replay slot. Your own saves stay. Close the game first.";
    }

    async void ReplayPick_Click(object sender, RoutedEventArgs e)
    {
        if (_busy || DataDir == null) { if (DataDir == null) Warn("No saves found yet."); return; }
        _busy = true; Progress.Visibility = Visibility.Visible; Progress.IsIndeterminate = true;
        try
        {
            var b = await Task.Run(() => Saves.ReplayBase(DataDir));
            if (b == null) { Warn("Mission Replay needs one save from the Prologue.\n\nStart a New Game, play until the first autosave (a few minutes into the Prologue), close the game, then press Pick a mission again. After that it's kept forever, and you can load your normal save again."); return; }
            Status("Loading missions…");
            if (!await EngineReady()) return;
            _story = await _engine.ListAsync(b.VersionDir);
            _storySlot = b;
            _chapter = 1;
            BuildChapters();
            ChapterBar.Visibility = Visibility.Visible;
            Status("Pick a chapter and a mission");
        }
        catch (Exception ex) { Warn("Couldn't load the missions: " + ex.Message); }
        finally { _busy = false; Progress.IsIndeterminate = false; Progress.Visibility = Visibility.Collapsed; }
    }

    void ReplayBack_Click(object sender, RoutedEventArgs e)
    {
        if (DataDir == null) return;
        if (Installer.GameRunning()) { Warn("Close the game first, then press Back to my game."); return; }
        if (!Ask("Put your own autosave back (the one from before the replay)?")) return;
        try { Saves.RestoreAutosave(DataDir); Status("Back to your game. Load your normal save."); }
        catch (Exception ex) { Warn("Couldn't go back: " + ex.Message); }
        LoadSaves(); ReplayRefresh();
    }

    void BuildChapters()
    {
        ChapterBar.Children.Clear();
        foreach (var (n, title) in _story.Chapters)
        {
            var rb = new RadioButton { Style = (Style)FindResource("Seg"), Content = $"{n}. {title}", GroupName = "chap", Tag = n, IsChecked = n == _chapter, Margin = new Thickness(0, 0, 6, 6) };
            rb.Checked += (s, _) => { _chapter = (int)((RadioButton)s).Tag; ShowChapter(); };
            ChapterBar.Children.Add(rb);
        }
        ShowChapter();
    }

    void ShowChapter()
    {
        MissionList.ItemsSource = _story.Missions.Where(m => m.Chapter == _chapter && m.State != "cut off").ToList();

    }

    void Mission_Click(object sender, RoutedEventArgs e)
    {
        if (((FrameworkElement)sender).Tag is StoryMission m) _ = MakeStory(m.Node, m.Title);
    }
    void ChapterStart_Click(object sender, RoutedEventArgs e) => _ = MakeStory("chapter " + _chapter, "the start of chapter " + _chapter);

    async Task MakeStory(string target, string what)
    {
        if (_busy || _storySlot == null || DataDir == null) return;
        if (Installer.GameRunning()) { Warn("Close the game first, then try again."); return; }
        if (!Ask($"Replay {what}?\n\nA save right before it goes into the replay slot. Your own saves stay, and Back to my game brings your autosave back.")) return;
        _busy = true; Progress.Visibility = Visibility.Visible; Progress.IsIndeterminate = true;
        try
        {
            Status("Backing up your saves…");
            await Task.Run(() => { Saves.BackupNow(DataDir); Saves.KeepAutosave(DataDir); });
            Status($"Getting {what} ready… (takes a few seconds)");
            var r = await _engine.MakeAsync(_storySlot.VersionDir, target);
            var slot = Saves.WriteReplay(DataDir, _storySlot, r.B0, r.B1);
            var n = int.Parse(slot[4..]) + 1;
            LoadSaves(); ReplayRefresh();
            Status($"Ready: {what} in Slot {n}");
            Dialog.Show(this, $"Ready!\n\n1. Start the game, Load Game, pick Slot {n} (the newest).\n2. Go to the mission marker on the map for {what}.\n3. When you're done: close the game, open the Manager, press Back to my game, then load your normal save.", "Got it");
        }
        catch (Exception ex) { Warn("Couldn't set up that replay: " + ex.Message); Status("Nothing was changed"); }
        finally { _busy = false; Progress.IsIndeterminate = false; Progress.Visibility = Visibility.Collapsed; }
    }
    void OpenSaves_Click(object sender, RoutedEventArgs e) { var d = Saves.SlotsDir(DataDir) ?? DataDir; if (d != null) Open(d); }
    void OpenBackups_Click(object sender, RoutedEventArgs e)
    {
        if (DataDir == null) return;
        var r = Saves.BackupRoot(DataDir);
        Directory.CreateDirectory(r);
        Open(r);
    }

    // ---------------------------------------------------------------- Updates
    // The app carries the mod, so there's one version and one button: the app fetches its new self, opens again and puts the mod in.
    bool _checking, _downloading;
    void UpdateState(string text, string dot, string button, bool enabled = true)
    {
        UpdateText.Text = text; Dot(UpdateDot, dot); UpdateBtn.Content = button; UpdateBtn.IsEnabled = enabled;
        if (Mods != null) RefreshHome();
    }
    async Task CheckUpdates()
    {
        if (_checking) return;
        _checking = true;
        UpdateState("Checking…", "Dim", "Check now", false);
        var (state, rel) = await Updater.CheckAsync();
        _update = state == UpdateResult.Newer ? rel : null;
        _checking = false;
        switch (state)
        {
            case UpdateResult.Newer: UpdateState($"{rel.Tag.TrimStart('v')} is out. You have {Installer.ModVersionBundled}", "Gold", "Check now"); break;
            case UpdateResult.Latest: UpdateState($"You have the latest version, {Installer.ModVersionBundled}", "Good", "Check now"); break;
            default: UpdateState("Couldn't reach GitHub. Check your internet and try again", "Bad", "Try again"); break;
        }
    }
    async void Update_Click(object sender, RoutedEventArgs e)
    {
        if (_update == null) { await CheckUpdates(); return; }
        if (Installer.GameRunning()) { Warn("Close the game first. The update replaces the mod's files."); return; }
        var rel = _update;
        try
        {
            _downloading = true;
            UpdateState($"Downloading {rel.Tag.TrimStart('v')}…", "Gold", "Check now", false);
            await Updater.ApplyAsync(rel, ShowProgress());
        }
        catch (Exception ex)
        {
            HideProgress();
            _downloading = false;
            UpdateState("The download didn't finish: " + ex.Message, "Bad", "Try again");
        }
    }
    /// After the app updated itself: the mod in the game's folder is brought up to the same version, with no second click.
    void FinishUpdate()
    {
        if (Mods == null) return;
        var installed = Installer.ModVersionInstalled(Mods);
        if (installed == null || CompareMod(installed) >= 0 || Installer.GameRunning() || Installer.FilesInUse(Mods)) return;
        try { Installer.InstallMod(Mods); Status($"Modesty 6 updated from {installed} to {Installer.ModVersionBundled}"); }
        catch (Exception ex) { Status("Couldn't update the mod by itself: " + ex.Message); }
        RefreshAll();
    }
    void AutoUpdate_Click(object sender, RoutedEventArgs e) { _cfg.AutoUpdate = AutoUpdate.IsChecked == true; SaveCfg(); }
    void GitHub_Click(object sender, RoutedEventArgs e) => Open($"https://github.com/{Updater.Repo}");
}

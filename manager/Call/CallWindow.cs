using System.IO;
using System.Reflection;
using System.Runtime.InteropServices;
using System.Windows;
using System.Windows.Interop;
using Microsoft.Web.WebView2.Core;
using Microsoft.Web.WebView2.Wpf;

namespace Modesty6Manager.Call;

/// Modesty Call: a phone-shaped window that sits bottom right over the game, always on top.
/// It is its own process (Modesty6Manager.exe --call), so a game crash, a fight or closing the phone in game
/// doesn't end the call. The call itself is WebRTC in WebView2 (phone.html); the friend joins from a web link.
public class CallWindow : Window
{
    const int FullW = 300, FullH = 600, MiniW = 300, MiniH = 200;
    readonly WebView2 _web = new();
    HwndSource _src;
    const int HotkeyId = 0x4D36;

    [DllImport("user32.dll")] static extern bool ReleaseCapture();
    [DllImport("user32.dll")] static extern IntPtr SendMessage(IntPtr h, int msg, IntPtr w, IntPtr l);
    [DllImport("user32.dll")] static extern bool RegisterHotKey(IntPtr h, int id, uint mods, uint vk);
    [DllImport("user32.dll")] static extern bool UnregisterHotKey(IntPtr h, int id);
    [DllImport("gdi32.dll")] static extern IntPtr CreateRoundRectRgn(int l, int t, int r, int b, int w, int h);
    [DllImport("user32.dll")] static extern int SetWindowRgn(IntPtr h, IntPtr rgn, bool redraw);

    public CallWindow()
    {
        Title = "Modesty Call";
        WindowStyle = WindowStyle.None;
        ResizeMode = ResizeMode.NoResize;
        Topmost = true;
        ShowInTaskbar = true;
        Background = System.Windows.Media.Brushes.Black;
        Content = _web;
        try { Icon = new System.Windows.Media.Imaging.BitmapImage(new Uri("pack://application:,,,/app.ico")); } catch { }
        Place(FullW, FullH);
        Loaded += async (_, _) => await Init();
        SourceInitialized += (_, _) =>
        {
            var h = new WindowInteropHelper(this).Handle;
            _src = HwndSource.FromHwnd(h);
            _src.AddHook(WndProc);
            RegisterHotKey(h, HotkeyId, 0x0002 | 0x0004, 0x50);  // Ctrl+Shift+P shows / hides
            Round();
        };
        Closed += (_, _) => { try { UnregisterHotKey(new WindowInteropHelper(this).Handle, HotkeyId); } catch { } };
    }

    // Bottom right of the screen the window is on (keeps the taskbar free).
    void Place(int w, int h)
    {
        var area = SystemParameters.WorkArea;
        Width = w;
        Height = h;
        Left = area.Right - w - 18;
        Top = area.Bottom - h - 18;
        Round();
    }
    void Round()
    {
        var hwnd = new WindowInteropHelper(this).Handle;
        if (hwnd == IntPtr.Zero) return;
        var dpi = System.Windows.Media.VisualTreeHelper.GetDpi(this);
        int w = (int)(Width * dpi.DpiScaleX), h = (int)(Height * dpi.DpiScaleY), r = (int)(30 * dpi.DpiScaleX);
        SetWindowRgn(hwnd, CreateRoundRectRgn(0, 0, w + 1, h + 1, r, r), true);
    }

    IntPtr WndProc(IntPtr hwnd, int msg, IntPtr w, IntPtr l, ref bool handled)
    {
        if (msg == 0x0312 && w.ToInt32() == HotkeyId)  // WM_HOTKEY
        {
            if (IsVisible && WindowState != WindowState.Minimized) Hide();
            else { Show(); WindowState = WindowState.Normal; Topmost = true; Activate(); }
            handled = true;
        }
        return IntPtr.Zero;
    }

    async Task Init()
    {
        var data = Path.Combine(Core.Paths.AppData, "call");
        Directory.CreateDirectory(data);
        using (var s = Assembly.GetExecutingAssembly().GetManifestResourceStream("phone.html"))
        using (var f = File.Create(Path.Combine(data, "phone.html")))
            s!.CopyTo(f);
        var env = await CoreWebView2Environment.CreateAsync(null, Path.Combine(data, "webview"),
            new CoreWebView2EnvironmentOptions("--autoplay-policy=no-user-gesture-required"));
        await _web.EnsureCoreWebView2Async(env);
        var core = _web.CoreWebView2;
        core.Settings.AreDefaultContextMenusEnabled = false;
        core.Settings.IsStatusBarEnabled = false;
        core.Settings.AreDevToolsEnabled = false;
        core.SetVirtualHostNameToFolderMapping("m6call.local", data, CoreWebView2HostResourceAccessKind.Allow);
        core.PermissionRequested += (_, e) =>
        {
            if (e.PermissionKind is CoreWebView2PermissionKind.Camera or CoreWebView2PermissionKind.Microphone)
            {
                e.State = CoreWebView2PermissionState.Allow;
                e.SavesInProfile = true;
            }
        };
        core.WebMessageReceived += (_, e) => OnMessage(e.TryGetWebMessageAsString());
        core.Navigate("https://m6call.local/phone.html");
    }

    void OnMessage(string m)
    {
        if (m == null) return;
        switch (m)
        {
            case "drag":
                ReleaseCapture();
                SendMessage(new WindowInteropHelper(this).Handle, 0xA1, (IntPtr)2, IntPtr.Zero);  // WM_NCLBUTTONDOWN, HTCAPTION
                break;
            case "mini": Place(MiniW, MiniH); break;
            case "full": Place(FullW, FullH); break;
            case "hide": Hide(); break;
            case "close": Close(); break;
            case "ring": Show(); Topmost = true; break;
            default:
                if (m.StartsWith("copy:")) { try { Clipboard.SetText(m[5..]); } catch { } }
                break;
        }
    }
}

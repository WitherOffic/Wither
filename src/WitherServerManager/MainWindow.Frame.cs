using System.Runtime.InteropServices;
using System.Windows;
using System.Windows.Interop;
using System.Windows.Media;
using System.Windows.Shell;
using System.Windows.Threading;

namespace WitherServerManager;

public partial class MainWindow
{
    const uint MonitorDefaultToNearest = 2;
    const int WindowPositionChanged = 0x0047;

    void TrackWindowFrame()
    {
        var chrome = WindowChrome.GetWindowChrome(this);
        var captionHeight = chrome.CaptionHeight;
        DispatcherOperation? pending = null;
        bool applyingRegion = false;
        SourceInitialized += (_, _) => ((HwndSource)PresentationSource.FromVisual(this)).AddHook(ObservePosition);
        StateChanged += (_, _) => ScheduleUpdate();
        DpiChanged += (_, _) => ScheduleUpdate();

        nint ObservePosition(nint handle, int message, nint wParam, nint lParam, ref bool handled)
        {
            if (message == WindowPositionChanged && WindowState == WindowState.Maximized) ScheduleUpdate();
            return 0;
        }

        void ScheduleUpdate()
        {
            // WindowChrome assigns its rectangular maximized region during native position changes.
            // Run after those messages, without responding to the position notification from SetWindowRgn.
            if (applyingRegion || pending is { Status: DispatcherOperationStatus.Pending }) return;
            pending = Dispatcher.BeginInvoke(DispatcherPriority.Render, UpdateFrame);
        }

        void UpdateFrame()
        {
            pending = null;
            if (WindowState == WindowState.Minimized) return;
            var handle = new WindowInteropHelper(this).Handle;
            if (handle == 0) return;
            applyingRegion = true;
            try
            {
                if (WindowState == WindowState.Maximized)
                {
                    UpdateMaximizedFrame(handle, chrome, captionHeight);
                }
                else
                {
                    AppSurface.Margin = default;
                    chrome.CaptionHeight = captionHeight;
                }
            }
            finally { applyingRegion = false; }
        }
    }

    void UpdateMaximizedFrame(nint handle, WindowChrome chrome, double captionHeight)
    {
        // Windows enlarges the maximized HWND past the work area by the resize frame.
        // Align the visible surface and the native region to the same work area.
        var monitor = MonitorFromWindow(handle, MonitorDefaultToNearest);
        var info = new MonitorInfo { Size = Marshal.SizeOf<MonitorInfo>() };
        var origin = new NativePoint();
        if (monitor == 0 || !GetMonitorInfo(monitor, ref info) ||
            !GetWindowRect(handle, out var frame) || !GetClientRect(handle, out var client) ||
            !ClientToScreen(handle, ref origin)) return;

        var left = Math.Max(info.Work.Left, origin.X);
        var top = Math.Max(info.Work.Top, origin.Y);
        var right = Math.Min(info.Work.Right, origin.X + client.Right);
        var bottom = Math.Min(info.Work.Bottom, origin.Y + client.Bottom);
        if (right <= left || bottom <= top) return;

        var dpi = VisualTreeHelper.GetDpi(this);
        var insets = new Thickness((left - origin.X) / dpi.DpiScaleX, (top - origin.Y) / dpi.DpiScaleY,
            (origin.X + client.Right - right) / dpi.DpiScaleX, (origin.Y + client.Bottom - bottom) / dpi.DpiScaleY);
        AppSurface.Margin = insets;
        chrome.CaptionHeight = captionHeight + insets.Top;

        var diameter = ((CornerRadius)FindResource("WindowRegionDiameter")).TopLeft;
        var region = CreateRoundRectRgn(left - frame.Left, top - frame.Top, right - frame.Left, bottom - frame.Top,
            (int)Math.Round(diameter * dpi.DpiScaleX), (int)Math.Round(diameter * dpi.DpiScaleY));
        // Windows takes ownership of the region on success.
        if (region != 0 && SetWindowRgn(handle, region, true) == 0) DeleteObject(region);
    }

    [DllImport("user32.dll")] static extern nint MonitorFromWindow(nint window, uint flags);
    [DllImport("user32.dll", EntryPoint = "GetMonitorInfoW")] static extern bool GetMonitorInfo(nint monitor, ref MonitorInfo info);
    [DllImport("user32.dll")] static extern bool GetWindowRect(nint window, out NativeRect rect);
    [DllImport("user32.dll")] static extern bool GetClientRect(nint window, out NativeRect rect);
    [DllImport("user32.dll")] static extern bool ClientToScreen(nint window, ref NativePoint point);
    [DllImport("gdi32.dll")] static extern nint CreateRoundRectRgn(int left, int top, int right, int bottom, int width, int height);
    [DllImport("user32.dll")] static extern int SetWindowRgn(nint window, nint region, bool redraw);
    [DllImport("gdi32.dll")] static extern bool DeleteObject(nint handle);

    [StructLayout(LayoutKind.Sequential)]
    struct MonitorInfo
    {
        public int Size;
        public NativeRect Monitor, Work;
        public uint Flags;
    }

    [StructLayout(LayoutKind.Sequential)]
    struct NativeRect { public int Left, Top, Right, Bottom; }

    [StructLayout(LayoutKind.Sequential)]
    struct NativePoint { public int X, Y; }
}

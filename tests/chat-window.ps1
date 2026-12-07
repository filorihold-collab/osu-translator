# Run in Windows PowerShell. F2 or a click on the chat adds a message.
# F3 toggles the gameplay title and hides the chat.
param(
    [switch]$AutoAdvance,
    [ValidateRange(0, 600)] [int]$CloseAfterSeconds = 0
)

$ErrorActionPreference = 'Stop'
$directory = Join-Path ([IO.Path]::GetTempPath()) ('osu-translator-fixture-' + [Guid]::NewGuid().ToString('N'))
[void](New-Item -ItemType Directory -Path $directory)
$fixturePath = Join-Path $directory 'osu.exe'

$source = @'
using System;
using System.Drawing;
using System.Drawing.Text;
using System.Runtime.InteropServices;

static class ChatFixture
{
    const string WindowClass = "SDL_app";
    const string LobbyTitle = "osu!";
    const string GameplayTitle = "osu! - Fixture Beatmap";
    static readonly WndProc Dispatch = HandleMessage;
    static readonly string[][] Messages = {
        new[] { "14:15", "Map Host", "Welcome to the room!" },
        new[] { "14:16", "RhythmFox", "Are we ready to start the next map?" },
        new[] { "14:16", "Luna", "Merci, je suis pr\u00eat \u00e0 jouer !" },
        new[] { "14:16", "RhythmFox", "Are we ready to start the next map?" },
        new[] { "14:17", "Natasha", "\u041f\u0440\u0438\u0432\u0435\u0442, \u0432\u0441\u0435\u043c!" },
        new[] { "14:18", "Map Host", "Please choose a beatmap after this round", "and keep the difficulty below six stars." }
    };

    static int visibleMessages = 1;
    static bool playing;

    [STAThread]
    static int Main(string[] args)
    {
        SetProcessDpiAwarenessContext(new IntPtr(-4));
        var instance = GetModuleHandle(null);
        var cls = new WindowDefinition {
            procedure = Marshal.GetFunctionPointerForDelegate(Dispatch), instance = instance,
            cursor = LoadCursor(IntPtr.Zero, new IntPtr(32512)), name = WindowClass
        };
        if (RegisterClass(ref cls) == 0) return Marshal.GetLastWin32Error();
        int width = Math.Min(956, GetSystemMetrics(0));
        int height = Math.Min(599, GetSystemMetrics(1) - 45);
        var window = CreateWindowEx(0, WindowClass, LobbyTitle, 0x00cf0000,
            (GetSystemMetrics(0) - width) / 2, (GetSystemMetrics(1) - height) / 2,
            width, height, IntPtr.Zero, IntPtr.Zero, instance, IntPtr.Zero);
        if (window == IntPtr.Zero) return Marshal.GetLastWin32Error();
        ShowWindow(window, 5);
        if (args[0] == "1") SetTimer(window, new UIntPtr(1), 4000, IntPtr.Zero);
        uint duration = UInt32.Parse(args[1]);
        if (duration != 0) SetTimer(window, new UIntPtr(2), duration * 1000, IntPtr.Zero);
        Message message;
        while (GetMessage(out message, IntPtr.Zero, 0, 0) > 0) {
            TranslateMessage(ref message);
            DispatchMessage(ref message);
        }
        return 0;
    }

    static IntPtr HandleMessage(IntPtr window, uint message, IntPtr wParam, IntPtr lParam)
    {
        switch (message) {
            case 0x0002: // WM_DESTROY
                PostQuitMessage(0);
                return IntPtr.Zero;
            case 0x0005: // WM_SIZE
                InvalidateRect(window, IntPtr.Zero, false);
                break;
            case 0x000f: // WM_PAINT
                Paint paint;
                var dc = BeginPaint(window, out paint);
                try {
                    Rect client;
                    GetClientRect(window, out client);
                    using (var graphics = Graphics.FromHdc(dc)) Draw(graphics, client);
                }
                finally { EndPaint(window, ref paint); }
                return IntPtr.Zero;
            case 0x0100: // WM_KEYDOWN
                if (wParam.ToInt32() == 0x71) AddMessage(window);
                if (wParam.ToInt32() == 0x72) {
                    playing = !playing;
                    SetWindowText(window, playing ? GameplayTitle : LobbyTitle);
                    InvalidateRect(window, IntPtr.Zero, false);
                }
                break;
            case 0x0113: // WM_TIMER
                if (wParam.ToInt32() == 2) DestroyWindow(window);
                else AddMessage(window);
                return IntPtr.Zero;
            case 0x0201: // WM_LBUTTONDOWN
                Rect bounds;
                GetClientRect(window, out bounds);
                int x = (short)(lParam.ToInt64() & 0xffff);
                int y = (short)((lParam.ToInt64() >> 16) & 0xffff);
                if (ChatArea(bounds).Contains(x, y)) AddMessage(window);
                return IntPtr.Zero;
        }
        return DefWindowProc(window, message, wParam, lParam);
    }

    static void AddMessage(IntPtr window)
    {
        if (playing || visibleMessages == Messages.Length) return;
        ++visibleMessages;
        InvalidateRect(window, IntPtr.Zero, false);
    }

    static Rectangle ChatArea(Rect client)
    {
        int top = client.bottom / 2;
        int left = client.right / 5;
        return new Rectangle(left, top, Math.Max(1, client.right - left - 30), Math.Max(1, client.bottom - top - 65));
    }

    static void Draw(Graphics graphics, Rect client)
    {
        graphics.Clear(Color.FromArgb(40, 36, 45));
        graphics.TextRenderingHint = TextRenderingHint.AntiAliasGridFit;
        Rectangle chat = ChatArea(client);
        using (var regular = new Font("Segoe UI", 15, FontStyle.Regular, GraphicsUnit.Pixel))
        using (var bold = new Font("Segoe UI", 15, FontStyle.Bold, GraphicsUnit.Pixel))
        using (var background = new SolidBrush(Color.FromArgb(24, 20, 29)))
        using (var timestamp = new SolidBrush(Color.FromArgb(157, 147, 162)))
        using (var author = new SolidBrush(Color.FromArgb(244, 191, 237)))
        using (var alignRight = new StringFormat { Alignment = StringAlignment.Far }) {
            string caption = playing ? "Playing  |  F3 to return" : "Chat  |  F2 or click = next message  |  F3 = play / return";
            graphics.DrawString(caption, bold, Brushes.White, chat.Left, chat.Top - 30);
            if (playing) return;
            graphics.FillRectangle(background, chat);
            graphics.FillRectangle(background, chat.Left, chat.Bottom + 4, chat.Width, 27);
            graphics.DrawString("Type a message...", regular, timestamp, chat.Left + 5, chat.Bottom + 6);
            graphics.SetClip(chat);
            float y = chat.Bottom - 8;
            for (int i = visibleMessages - 1; i >= 0; --i) {
                string[] entry = Messages[i];
                y -= 19 * (entry.Length - 2) + 4;
                graphics.DrawString(entry[0], regular, timestamp, chat.Left + 4, y);
                graphics.DrawString(entry[1], bold, author, new RectangleF(chat.Left + 47, y, 93, 22), alignRight);
                for (int j = 2; j < entry.Length; ++j) {
                    graphics.DrawString(entry[j], regular, Brushes.White, chat.Left + 147, y + 19 * (j - 2));
                }
            }
        }
    }

    delegate IntPtr WndProc(IntPtr hwnd, uint message, IntPtr wParam, IntPtr lParam);
    [StructLayout(LayoutKind.Sequential, CharSet = CharSet.Unicode)]
    struct WindowDefinition
    {
        public uint style;
        public IntPtr procedure;
        public int classExtra, windowExtra;
        public IntPtr instance, icon, cursor, background;
        public string menu, name;
    }
    [StructLayout(LayoutKind.Sequential)]
    struct Rect { public int left, top, right, bottom; }
    [StructLayout(LayoutKind.Sequential)]
    struct Paint { public IntPtr dc; public int erase; public Rect rect; public int restore, update; [MarshalAs(UnmanagedType.ByValArray, SizeConst = 32)] public byte[] reserved; }
    [StructLayout(LayoutKind.Sequential)]
    struct Message { public IntPtr window; public uint id; public IntPtr wParam, lParam; public uint time; public int x, y; public uint reserved; }

    [DllImport("kernel32", CharSet = CharSet.Unicode)] static extern IntPtr GetModuleHandle(string name);
    [DllImport("user32")] static extern bool SetProcessDpiAwarenessContext(IntPtr context);
    [DllImport("user32", CharSet = CharSet.Unicode, SetLastError = true)] static extern ushort RegisterClass(ref WindowDefinition cls);
    [DllImport("user32", CharSet = CharSet.Unicode)] static extern IntPtr LoadCursor(IntPtr instance, IntPtr cursor);
    [DllImport("user32")] static extern int GetSystemMetrics(int nIndex);
    [DllImport("user32", CharSet = CharSet.Unicode, SetLastError = true)] static extern IntPtr CreateWindowEx(int exStyle, string cls, string title, uint style, int x, int y, int width, int height, IntPtr parent, IntPtr menu, IntPtr instance, IntPtr parameter);
    [DllImport("user32")] static extern bool ShowWindow(IntPtr window, int command);
    [DllImport("user32")] static extern bool DestroyWindow(IntPtr window);
    [DllImport("user32")] static extern UIntPtr SetTimer(IntPtr window, UIntPtr id, uint duration, IntPtr proc);
    [DllImport("user32", CharSet = CharSet.Unicode)] static extern int GetMessage(out Message message, IntPtr window, uint min, uint max);
    [DllImport("user32")] static extern bool TranslateMessage(ref Message message);
    [DllImport("user32", CharSet = CharSet.Unicode)] static extern IntPtr DispatchMessage(ref Message message);
    [DllImport("user32", CharSet = CharSet.Unicode)] static extern IntPtr DefWindowProc(IntPtr window, uint message, IntPtr wParam, IntPtr lParam);
    [DllImport("user32")] static extern void PostQuitMessage(int exitCode);
    [DllImport("user32")] static extern IntPtr BeginPaint(IntPtr window, out Paint paint);
    [DllImport("user32")] static extern bool EndPaint(IntPtr window, ref Paint paint);
    [DllImport("user32")] static extern bool GetClientRect(IntPtr window, out Rect rect);
    [DllImport("user32")] static extern bool InvalidateRect(IntPtr window, IntPtr rect, bool erase);
    [DllImport("user32", CharSet = CharSet.Unicode)] static extern bool SetWindowText(IntPtr window, string title);
}
'@

try {
    Add-Type -TypeDefinition $source -ReferencedAssemblies 'System.Drawing' -OutputType WindowsApplication -OutputAssembly $fixturePath
    $child = Start-Process -FilePath $fixturePath -ArgumentList @([int]$AutoAdvance.IsPresent, $CloseAfterSeconds) -PassThru
    $child.WaitForExit()
    if ($child.ExitCode -ne 0) { throw "Chat fixture exited with code $($child.ExitCode)." }
}
finally {
    if (Test-Path -LiteralPath $fixturePath) { Remove-Item -LiteralPath $fixturePath }
    Remove-Item -LiteralPath $directory
}

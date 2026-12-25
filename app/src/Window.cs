// The window. A quiet tool, like the mod's own menu (sandbox\style.h): the menu's own Purple (kPalettes there, the one a new player gets), room instead of frames, and one bright colour for the one thing to press.
// `Sand` is that bright colour's old name.
using System;
using System.Collections.Generic;
using System.ComponentModel;
using System.IO;
using System.Linq;
using System.Text;
using System.Threading;
using System.Threading.Tasks;
using System.Windows;
using System.Windows.Automation;
using System.Windows.Automation.Peers;
using System.Windows.Controls;
using System.Windows.Documents;
using System.Windows.Input;
using System.Windows.Markup;
using System.Windows.Media;
using System.Windows.Media.Imaging;
using System.Windows.Threading;

sealed class MainWindow : Window {
    readonly Place p; readonly IEdition edition; readonly Memory memory; readonly Log log;
    readonly Border page = new Border(); Status now; Offer offer; Job job; string said = ""; bool saidBad, webAsked; double done = -1; string step = ""; TextBlock stepText; ProgressBar bar; readonly DispatcherTimer timer = new DispatcherTimer();
    // After Play: doing is what the big button says, sent the heading once the work is done (Work.Starting and so on), held runs while the button can't be pressed again
    string doing = "", sent = ""; readonly System.Diagnostics.Stopwatch held = new System.Diagnostics.Stopwatch(); internal const int Hold = 10;
    Button big; readonly Movie movie; readonly System.Diagnostics.Stopwatch turned = new System.Diagnostics.Stopwatch();

    public static int Run(Place p, IEdition edition, Memory memory, Log log) {
        var app = new Application { ShutdownMode = ShutdownMode.OnMainWindowClose };
        var w = new MainWindow(p, edition, memory, log); log.Add("The app is open (app " + Built.Version + "). It only looks until you press something.");
        app.DispatcherUnhandledException += (s, e) => { log.Bad("Something went wrong in this window.", new[] { e.Exception.GetType().Name + ": " + e.Exception.Message }); w.Say_("Something went wrong in this window. Close it and open it again.", true); e.Handled = true; };
#if TEST
        TryOut = true;
        if (AutoClose > 0) { w.ShowActivated = false; w.ShowInTaskbar = false; w.WindowStartupLocation = WindowStartupLocation.Manual; w.Left = -4000; w.Top = 0; var t = new DispatcherTimer { Interval = TimeSpan.FromSeconds(AutoClose) }; t.Tick += (s, e) => Environment.Exit(0); t.Start(); }  // for the test of the real window: out of sight, and it closes by itself
        if (AutoClose > 0) { w.PreviewKeyDown += (s, e) => e.Handled = true; w.Activated += (s, e) => log.Add("TEST: active, in front of everything: " + (GetForegroundWindow() == new System.Windows.Interop.WindowInteropHelper(w).Handle)); }  // keys of who is at the PC are never for it
        // Pressed from inside: when a test presses through Windows' screen reader door, Windows brings the window to the front, and takes the keyboard from who is at the PC
        if (AutoClose > 0) { string door = Path.Combine(p.Own, "..", "..", "press.txt"); var ask = new DispatcherTimer { Interval = TimeSpan.FromMilliseconds(100) }; ask.Tick += (s, e) => { if (!File.Exists(door)) return; string n = File.ReadAllText(door); File.Delete(door); if (n == "X") { SendMessage(new System.Windows.Interop.WindowInteropHelper(w).Handle, 0x112, (IntPtr)0xF060, IntPtr.Zero); return; } var b = All_(w.page).OfType<Button>().FirstOrDefault(x => AutomationProperties.GetName(x).StartsWith(n)); if (b == null) log.Bad("TEST: no button " + n); else b.RaiseEvent(new RoutedEventArgs(System.Windows.Controls.Primitives.ButtonBase.ClickEvent)); }; ask.Start(); }
        if (AutoClose > 0) w.SourceInitialized += (s, e) => { IntPtr h = new System.Windows.Interop.WindowInteropHelper(w).Handle; SetWindowLong(h, -20, GetWindowLong(h, -20) | 0x08000000); };  // it can never get the keyboard of who is at the PC
        if (Film > 0) { var near = new DispatcherTimer { Interval = TimeSpan.FromMilliseconds(100) }; near.Tick += (s, e) => { w.movie.Near(.8); if (w.movie.Rounds >= Film) { File.WriteAllText(Path.Combine(p.Own, "rounds.txt"), "" + w.movie.Rounds); near.Stop(); } }; near.Start(); }
#endif
        w.Loaded += (s, e) => w.Begin(); app.Run(w); return 0;
    }

    // ---- Colours, letters, shapes ----
    static Brush B(string hex) { var b = new SolidColorBrush((Color)ColorConverter.ConvertFromString(hex)); b.Freeze(); return b; }
    static readonly bool Contrast = SystemParameters.HighContrast;  // Windows' own colours for who needs them
    static readonly Brush Back = Contrast ? SystemColors.WindowBrush : B("#15101D"), Panel_ = Contrast ? SystemColors.WindowBrush : B("#241B33"), Tile = Contrast ? SystemColors.ControlBrush : B("#35284A"), Hot = Contrast ? SystemColors.HighlightBrush : B("#7A3FB0"),
        Rule = Contrast ? SystemColors.WindowTextBrush : B("#3A3150"), Light = Contrast ? SystemColors.WindowTextBrush : B("#F2ECFA"), Dim = Contrast ? SystemColors.WindowTextBrush : B("#C2B7D3"), Sand = Contrast ? SystemColors.HighlightBrush : B("#D58CFF"), SandHot = Contrast ? SystemColors.HighlightBrush : B("#E6B8FF"),
        Ink = Contrast ? SystemColors.HighlightTextBrush : B("#1C1126"), Yes = Contrast ? SystemColors.WindowTextBrush : B("#86C98A"), Edge = Contrast ? SystemColors.WindowTextBrush : B("#9A8DAE"), Care = Contrast ? SystemColors.WindowTextBrush : B("#E8C35A"), No = Contrast ? SystemColors.WindowTextBrush : B("#F58E80");
    static readonly ControlTemplate Shape = (ControlTemplate)XamlReader.Parse(
        "<ControlTemplate xmlns='http://schemas.microsoft.com/winfx/2006/xaml/presentation' xmlns:x='http://schemas.microsoft.com/winfx/2006/xaml' TargetType='Button'>" +
        "<Grid x:Name='b'><Border Background='{TemplateBinding Background}' CornerRadius='4' Padding='{TemplateBinding Padding}'><ContentPresenter HorizontalAlignment='{TemplateBinding HorizontalContentAlignment}' VerticalAlignment='Center' RecognizesAccessKey='True'/></Border>" +
        "<Border BorderBrush='{TemplateBinding BorderBrush}' BorderThickness='{TemplateBinding BorderThickness}' CornerRadius='4'/><Border BorderBrush='{Binding Tag, RelativeSource={RelativeSource TemplatedParent}}' BorderThickness='3' Margin='3' CornerRadius='2'/></Grid>" +
        "<ControlTemplate.Triggers><Trigger Property='IsEnabled' Value='False'><Setter TargetName='b' Property='Opacity' Value='0.55'/></Trigger></ControlTemplate.Triggers></ControlTemplate>");
    static readonly Style Bar = Contrast ? null : (Style)XamlReader.Parse(  // Windows' own scroll bar is bright white
        "<Style xmlns='http://schemas.microsoft.com/winfx/2006/xaml/presentation' xmlns:x='http://schemas.microsoft.com/winfx/2006/xaml' TargetType='ScrollBar'><Setter Property='Width' Value='14'/><Setter Property='MinWidth' Value='14'/><Setter Property='Template'><Setter.Value><ControlTemplate TargetType='ScrollBar'>" +
        "<Grid Background='#1C1428'><Track x:Name='PART_Track' IsDirectionReversed='True'><Track.DecreaseRepeatButton><RepeatButton Command='ScrollBar.PageUpCommand' Opacity='0' Focusable='False' AutomationProperties.Name='Up a page'/></Track.DecreaseRepeatButton><Track.IncreaseRepeatButton><RepeatButton Command='ScrollBar.PageDownCommand' Opacity='0' Focusable='False' AutomationProperties.Name='Down a page'/></Track.IncreaseRepeatButton>" +
        "<Track.Thumb><Thumb MinHeight='28'><Thumb.Template><ControlTemplate TargetType='Thumb'><Border Background='#9A8DAE' CornerRadius='4' Margin='3,2'/></ControlTemplate></Thumb.Template></Thumb></Track.Thumb></Track></Grid></ControlTemplate></Setter.Value></Setter></Style>");
    static TextBlock T(string s, double size, Brush c, bool bold = false) { return new TextBlock { Text = s, FontSize = size, Foreground = c, TextWrapping = TextWrapping.Wrap, FontWeight = bold ? FontWeights.SemiBold : FontWeights.Normal }; }
    Button Btn(string s, Action act, bool main = false, string name = null) {
        Brush usual = main ? Sand : Tile, hot = main ? SandHot : Hot;
        var b = new Button { Template = Shape, Background = usual, BorderBrush = main ? usual : Edge, BorderThickness = new Thickness(1), Foreground = main ? Ink : Light, FontSize = main ? 24 : 15, FontWeight = main ? FontWeights.SemiBold : FontWeights.Normal, Padding = main ? new Thickness(20, 12, 20, 14) : new Thickness(12, 6, 12, 7), Margin = main ? new Thickness(0) : new Thickness(0, 0, 8, 8), Cursor = Cursors.Hand, FocusVisualStyle = null,
            Content = new TextBlock { Text = s, TextWrapping = TextWrapping.Wrap, TextAlignment = TextAlignment.Center } };
        Action look = () => { bool h = b.IsMouseOver; b.Background = h ? hot : usual; if (Contrast && !main) b.Foreground = h ? SystemColors.HighlightTextBrush : Light; bool k = b.IsKeyboardFocused; b.BorderBrush = k ? Light : main ? usual : Edge; b.BorderThickness = new Thickness(k ? 3 : 1); b.Tag = k && main ? Ink : null; };  // the light frame shows where the keyboard is, with a dark one inside it on the bright button
        b.MouseEnter += (x, e) => look(); b.MouseLeave += (x, e) => look(); b.GotKeyboardFocus += (x, e) => look(); b.LostKeyboardFocus += (x, e) => look();
        b.Click += (x, e) => { if (!turned.IsRunning || turned.ElapsedMilliseconds > 500) { turned.Restart(); act(); } else log.More("A press came too soon after the last one, so it doesn't count: " + s + ".", By()); };  // the second half of a double click must not press what just came under the mouse
         AutomationProperties.SetName(b, name ?? s); return b;
    }
    static ImageSource small;
    static ImageSource Small { get { if (small == null) using (Stream s = typeof(MainWindow).Assembly.GetManifestResourceStream("rykers.ico")) { var d = BitmapDecoder.Create(s, BitmapCreateOptions.None, BitmapCacheOption.OnLoad); small = d.Frames.OrderBy(f => Math.Abs(f.PixelWidth - 128)).First(); } return small; } }
    static ImageSource Whole() { using (Stream s = typeof(MainWindow).Assembly.GetManifestResourceStream("rykers.ico")) return BitmapFrame.Create(s, BitmapCreateOptions.None, BitmapCacheOption.OnLoad); }

    // ---- What it's doing: the log, live. The same lines as in the file, on a solid ground, to be selected and copied ----
    readonly List<Entry> lines = new List<Entry>(); readonly StackPanel story = new StackPanel { Margin = new Thickness(0, 18, 0, 0) }; TextBox text; Button fold, details; Panel under; bool withDetails;
    void MakeStory() {
        var top = new WrapPanel(); fold = Btn("Show what it's doing", () => { bool open = under.Visibility == Visibility.Visible; memory["log"] = open ? "folded" : "open"; Fold(); }); details = Btn("Details", () => { withDetails = !withDetails; Fold(); Fill(); });
        top.Children.Add(fold); story.Children.Add(top);
        text = new TextBox { IsReadOnly = true, IsReadOnlyCaretVisible = true, TextWrapping = TextWrapping.Wrap, FontSize = 14, Height = 176, Background = Panel_, Foreground = Light, BorderBrush = Rule, BorderThickness = new Thickness(1), Padding = new Thickness(8, 6, 8, 6), VerticalScrollBarVisibility = ScrollBarVisibility.Auto, SelectionBrush = Sand, IsTabStop = true };
        AutomationProperties.SetName(text, "What it's doing, the newest line last");
        var low = new WrapPanel { Margin = new Thickness(0, 8, 0, 0) }; low.Children.Add(details);
        low.Children.Add(Btn("Copy log", () => CopyLog(text.SelectionLength > 0 ? text.SelectedText : string.Join("\r\n", lines.SelectMany(e => Log.Lines(e, true, "yyyy-MM-dd HH:mm:ss")))), false, "Copy log. Only the marked part, if you marked some"));
        low.Children.Add(Btn("Open log file", () => { if (File.Exists(log.File_)) Shell.Open(p, log.File_); })); low.Children.Add(Btn("Clear view", () => { lines.Clear(); Fill(); }, false, "Clear view. The log file stays"));
        under = new StackPanel(); under.Children.Add(text); under.Children.Add(low); story.Children.Add(under); Fold(); Fill();
        log.Added += e => Dispatcher.BeginInvoke(new Action(() => { lines.Add(e); if (lines.Count > 2000) { lines.RemoveRange(0, 500); Fill(); return; } bool atEnd = text.VerticalOffset + text.ViewportHeight >= text.ExtentHeight - 24; int from = text.SelectionStart, len = text.SelectionLength; if (text.Text == Nothing) text.Text = ""; text.AppendText((text.Text == "" ? "" : "\r\n") + string.Join("\r\n", Log.Lines(e, withDetails, "HH:mm:ss"))); if (len > 0) text.Select(from, len); if (atEnd) text.ScrollToEnd(); }));  // it follows by itself, unless the reader went up
    }
    void CopyLog(string s) { bool home = job == null && back == null; Paste_(s, "The log is copied."); if (home) Home(); else Say_(""); }
    const string Nothing = "Nothing yet. Every step shows here as it happens, and nothing is done that isn't written down.";
    void Fill() { text.Text = lines.Count == 0 ? Nothing : string.Join("\r\n", lines.SelectMany(e => Log.Lines(e, withDetails, "HH:mm:ss"))); text.ScrollToEnd(); }
    void Fold() {
        string m = memory["log"]; bool open = m != "folded"; under.Visibility = open ? Visibility.Visible : Visibility.Collapsed;
        ((TextBlock)fold.Content).Text = (open ? "Hide" : "Show") + " what it's doing"; AutomationProperties.SetName(fold, (open ? "Hide" : "Show") + " what it's doing"); ((TextBlock)details.Content).Text = withDetails ? "Fewer details" : "Details"; AutomationProperties.SetName(details, withDetails ? "Fewer details" : "Details: every file with its folder");
    }
    StackPanel WithStory(StackPanel all) { var was = story.Parent as Panel; if (was != null) was.Children.Remove(story); Fold(); all.Children.Add(story); Dispatcher.BeginInvoke(DispatcherPriority.Loaded, new Action(() => text.ScrollToEnd())); return all; }

    // Enter or Space held down is one press: it must not go through the next pages by itself
    protected override void OnPreviewKeyDown(KeyEventArgs e) { if (e.IsRepeat && (e.Key == Key.Enter || e.Key == Key.Space) && !(e.OriginalSource is TextBox)) e.Handled = true; base.OnPreviewKeyDown(e); }
    static MainWindow() { Shape.Seal(); if (Bar != null) Bar.Seal(); }
    public MainWindow(Place place, IEdition ed, Memory m, Log l) {
        p = place; edition = ed; memory = m; log = l;
        Title = "Rykers Mod"; base.Icon = Whole(); Background = Back; FontFamily = new FontFamily("Segoe UI"); FontSize = 15; Foreground = Light; UseLayoutRounding = true;
        TextOptions.SetTextFormattingMode(this, TextFormattingMode.Ideal);
        Rect area = SystemParameters.WorkArea; double big_ = LetterScale();
        Width = Math.Min(1100 * big_, area.Width); Height = Math.Min(860 * big_, area.Height); MinWidth = Math.Min(380 * big_, area.Width); MinHeight = Math.Min(320, area.Height); WindowStartupLocation = WindowStartupLocation.CenterScreen;
        page.Padding = new Thickness(28, 20, 28, 16); if (big_ > 1) page.LayoutTransform = new ScaleTransform(big_, big_);
        if (Bar != null) { page.Resources.Add(typeof(System.Windows.Controls.Primitives.ScrollBar), Bar); }
        movie = new Movie(m, l); movie.Changed += () => { Ground(); if (job == null && now != null && back == null) Home(); Move(); };
        scroll = new ScrollViewer { VerticalScrollBarVisibility = ScrollBarVisibility.Auto, HorizontalScrollBarVisibility = ScrollBarVisibility.Disabled, Content = page, Focusable = false }; var under_ = new Grid(); under_.Children.Add(movie); under_.Children.Add(scroll); Content = under_; if (Bar != null) scroll.Resources.Add(typeof(System.Windows.Controls.Primitives.ScrollBar), Bar);
        scroll.SizeChanged += (s, e) => FitLog(); page.SizeChanged += (s, e) => FitLog();
        PreviewKeyDown += (s, e) => { if (e.Key == Key.Escape && back != null) { back(); e.Handled = true; } else if (e.Key == Key.F5 && job == null) { Refresh(); e.Handled = true; } };
        PreviewKeyDown += (s, e) => { if (e.IsRepeat && (e.Key == Key.Enter || e.Key == Key.Space)) e.Handled = true; };  // a key held down presses once
        Activated += (s, e) => { Move(); if (job == null && now != null && timer.IsEnabled) Refresh(true); }; Deactivated += (s, e) => Move(); StateChanged += (s, e) => Move(); IsVisibleChanged += (s, e) => Move();
        timer.Interval = TimeSpan.FromSeconds(2); timer.Tick += (s, e) => { Move(); if (held.Elapsed.TotalSeconds >= Hold) Free(); if (job != null || now == null) return; if (now.Busy || work_.Looker.GameRuns() != now.GameRuns || now.Loading != null && work_.Looker.Loading() == null) Refresh(true); if (waited != null && now.Loading != null) waited.Text = Waited(now.Loading.Value); if (Started.IsRunning && Started.Elapsed.TotalSeconds > 45 && !now.GameRuns) { Started.Reset(); sent = ""; Say_(NoStart, true); log.Bad(NoStart); if (back == null) Home(); } };
        Closing += (s, e) => { if (job != null) { e.Cancel = true; if (!closing) log.More("The window is being closed. I stop first.", By()); closing = true; if (answer != null) answer(); job.Cancel.Cancel(); } };  // first what is being done comes to a clean stop
        work_ = new Work(p, edition, memory, log, new Job()); MakeStory();
    }
    // The log takes the room the page leaves, so in a window of the usual size nothing has to be scrolled. It never gets smaller than a few lines
    internal const double LogLow = 96, LogHigh = 420;
    void FitLog() {
        if (under.Visibility != Visibility.Visible || !page.IsAncestorOf(text) || scroll.ActualHeight <= 0) return;
        double big = page.LayoutTransform is ScaleTransform ? ((ScaleTransform)page.LayoutTransform).ScaleY : 1, rest = page.DesiredSize.Height / big - text.Height, h = Math.Floor(Math.Max(LogLow, Math.Min(LogHigh, scroll.ActualHeight / big - rest - 1)));
        if (Math.Abs(h - text.Height) < 1) return;
        bool atEnd = text.VerticalOffset + text.ViewportHeight >= text.ExtentHeight - 24; text.Height = h; if (atEnd) Dispatcher.BeginInvoke(DispatcherPriority.Loaded, new Action(() => text.ScrollToEnd()));
    }
    readonly ScrollViewer scroll;
    void Ground() {  // with a picture behind it, the page is a nearly solid sheet, so every word reads well on the brightest of them
        bool seen = movie.Seen; page.Background = seen ? Sheet : null; page.Margin = seen ? new Thickness(14, 64, 14, 14) : new Thickness(0); page.CornerRadius = new CornerRadius(seen ? 6 : 0); page.Padding = seen ? new Thickness(20, 18, 20, 12) : new Thickness(28, 20, 28, 16);
    }
    void Move() {
        if (now != null && now.GameRuns) { movie.Let(); return; }
        bool front = IsActive;
#if TEST
        front = front || Film >= 0;
#endif
        movie.Go(front && IsVisible && WindowState != WindowState.Minimized && job == null);
    }
    static readonly Brush Sheet = B("#DB15101D");
    bool closing; Action back; readonly Work work_;
    static double LetterScale() {  // Settings, Accessibility, Text size
#if TEST
        if (Letters > 0) return Letters;
#endif
        try { object v = Microsoft.Win32.Registry.GetValue(@"HKEY_CURRENT_USER\Software\Microsoft\Accessibility", "TextScaleFactor", 100); return v is int ? Math.Max(1, Math.Min(2.25, (int)v / 100.0)) : 1; } catch (Exception) { return 1; }
    }
    public void Begin() { ShowLooking(); Refresh(); timer.Start(); }

    // Looks again, beside the window. `quiet`: by itself, as when the window comes to the front. Then the page stays as it is unless something changed
    bool looking, again; string shown = "";
    static string Face(Status s) { return s.Word + "|" + s.GameRuns + s.Building + s.CanGoBack + s.CanPlay + "|" + Program.Text(s); }
    void Refresh(bool quiet = false) {
        if (looking) { again |= !quiet; return; } looking = true;
        Task.Factory.StartNew(() => work_.Looker.Look(offer)).ContinueWith(t => {
            looking = false; if (again) { again = false; if (job == null) { Refresh(); return; } }
            if (t.IsFaulted) { Exception e = t.Exception.GetBaseException(); if (quiet && now != null) return; log.Bad("I couldn't look just now. " + Say.Why(e), new[] { e.GetType().Name }); said = Say.Why(e); saidBad = true; if (now == null) now = new Status { Head = "I can't look just now", Sub = "Press F5 to try again.", Next = Step.Fix, Word = "Fix" }; }
            else { Status was = now; now = t.Result; movie.Look(now.Pack); if (was != null && job == null) Turned(was, quiet); }
            if (job == null) { if (!quiet || back == null && Face(now) != shown) Home(); AskWeb(); Move(); }
        }, TaskScheduler.FromCurrentSynchronizationContext());
    }
    // The old message goes when things have changed, and what changed is said
    internal readonly System.Diagnostics.Stopwatch Started = new System.Diagnostics.Stopwatch(), Ran = new System.Diagnostics.Stopwatch();
    public const string Closed_ = "The game closed right away. Press Fix. If it happens again, press Report a bug.", NoStart = "The game didn't start, or it closed right away. Press Fix. If it happens again, press Report a bug.";
    internal void Turned(Status was, bool quiet) {
        if (now.GameRuns && !was.GameRuns) { Ran.Restart(); Started.Reset(); sent = ""; if (quiet) Say_(""); }
        else if (!now.GameRuns && was.GameRuns && quiet) { bool soon = Ran.IsRunning && Ran.Elapsed.TotalSeconds < 60; Ran.Reset(); Say_(soon ? Closed_ : "", soon); if (soon) log.Bad(Closed_); }
        else if (quiet && was.Has("parts") && !now.Has("parts") && now.Mods != null) { sent = ""; Say_("ViceHook and Kerosene are there now." + (now.Have != null ? " Press Play." : "")); }
        else if (quiet && Face(was).Split('|')[0] != now.Word) { sent = ""; Say_(""); }
    }
    void Say_(string s, bool bad = false, bool look = false) { said = s; saidBad = bad; saidLook = look; } bool saidLook;
    void AskWeb() {  // once each time the window is opened, if there is an address at all
        if (webAsked || p.Site == "") return; webAsked = true; log.Add("Asking " + new Uri(p.Site).Host + " for a newer version. Nothing about you or this PC is sent.");
        Task.Factory.StartNew(() => work_.LookForUpdate()).ContinueWith(t => { if (t.IsFaulted) { log.Bad(Say.Why(t.Exception.GetBaseException())); return; } offer = t.Result; log.Good(offer == null ? "There is no update there right now." : "The newest version there is " + offer.Version + "."); if (offer != null && job == null && back == null) Refresh(); }, TaskScheduler.FromCurrentSynchronizationContext());
    }

    // ---- Pages ----
    Grid Head_(bool help = false) {
        var top = new Grid { Margin = new Thickness(0, 0, 0, 14) }; foreach (var w in new[] { GridLength.Auto, new GridLength(1, GridUnitType.Star), GridLength.Auto }) top.ColumnDefinitions.Add(new ColumnDefinition { Width = w });
        var pic = new Image { Source = Small, Width = 40, Height = 40, Margin = new Thickness(0, 0, 12, 0), VerticalAlignment = VerticalAlignment.Top }; RenderOptions.SetBitmapScalingMode(pic, BitmapScalingMode.HighQuality); AutomationProperties.SetName(pic, "");
        var t = new StackPanel { VerticalAlignment = VerticalAlignment.Center }; t.Children.Add(T("Rykers Mod", 18, Light, true)); t.Children.Add(T(edition.Title + (now != null && now.Pack != null && now.Pack.Version != null ? " " + now.Pack.Version : ""), 13, Dim)); Grid.SetColumn(t, 1);
        top.Children.Add(pic); top.Children.Add(t); if (help) { var h = Btn("Help", () => Read("Help", Help())); h.Margin = new Thickness(12, 0, 0, 0); h.VerticalAlignment = VerticalAlignment.Top; var right = new StackPanel { Orientation = Orientation.Horizontal }; right.Children.Add(h); Grid.SetColumn(right, 2); top.Children.Add(right); } return top;
    }
    static void Live(UIElement e) { AutomationProperties.SetLiveSetting(e, AutomationLiveSetting.Polite); }
    static void Tell(FrameworkElement e) { if (AutomationPeer.ListenerExists(AutomationEvents.LiveRegionChanged)) { AutomationPeer a = UIElementAutomationPeer.CreatePeerForElement(e); if (a != null) a.RaiseAutomationEvent(AutomationEvents.LiveRegionChanged); } }  // a screen reader says it aloud
    void Show(StackPanel s, Action goBack, UIElement focus) { page.Child = s; back = goBack; scroll.ScrollToTop(); if (focus != null && (IsActive || !IsLoaded && !Hidden_)) Dispatcher.BeginInvoke(DispatcherPriority.Loaded, new Action(() => focus.Focus())); }
#if TEST
    static bool Hidden_ { get { return AutoClose > 0; } }  // a test's window out of sight never asks for the keyboard: somebody may be typing
#else
    const bool Hidden_ = false;
#endif
    void ShowLooking() { var all = new StackPanel(); all.Children.Add(Head_()); var t = T("Looking...", 24, Light, true); Live(t); all.Children.Add(t); Show(all, null, null); }

    public const string Keys = "In the game: load your story and walk. Sandbox starts by itself. Hold Q for the menu.", Maps = "Maps need DLSS, FSR or XeSS: turn one on in the game's graphics settings.";
    // French keyboards (AZERTY): who walks with Z Q S D there has the menu on A, as the mod reads it from Vodka's own keys (sandbox\playkeys.h)
    public const string OnFrench = "French keyboard? If you walk with Z Q S D (Vodka, F10), hold A for the menu, not Q.";
    [System.Runtime.InteropServices.DllImport("user32")] static extern uint MapVirtualKeyEx(uint code, uint how, IntPtr layout); [System.Runtime.InteropServices.DllImport("user32")] static extern IntPtr GetKeyboardLayout(uint thread);
    internal static bool French = MapVirtualKeyEx(0x10, 1, GetKeyboardLayout(0)) == 'A';  // the key beside Tab says A
    static string KeysHere { get { return Keys + (French ? "\n" + OnFrench : ""); } }
    internal static string OpenNext(string name) { return "This app also starts your game. Next time, open " + (name == null ? "it again" : name + " in the folder you unzipped") + " and press Play."; }  // name: what its file is called now, also when Windows didn't let it change that
    internal const string NewName = "This app's file is called " + Pack.Later + " now. Next time, open " + Pack.Later + " in the folder you unzipped."; bool renamed;  // after a Play or Fix that renamed it
    TextBlock waited;  // how long the game has been loading
    static string Waited(DateTime since) {
        int s = Math.Max(0, (int)(DateTime.Now - since).TotalSeconds); return "Loading for " + (s < 60 ? s + " seconds." : s / 60 + " min " + s % 60 + " s.") + (s < 600 ? "" : " That's unusually long. Is nothing moving at all? Then close the game, press Fix, and try again.");
    }
    string Again { get { return sent == Work.InLauncher && !TryOut ? "Open your launcher again" : "Play"; } }
    void Free() { held.Reset(); if (back != null || job != null || sent == "" || big == null || big.IsEnabled) return; big.IsEnabled = true; ((TextBlock)big.Content).Text = Again; AutomationProperties.SetName(big, Again); }
    bool checks, removed; string won = "";  // won: the version that was just put in. Then big green words say so, and what to press next, until something else is pressed
    static readonly System.Text.RegularExpressions.Regex Plain = new System.Text.RegularExpressions.Regex(@"\A(Rykers Mod|Version) [\d.]+ (is installed\.( Press Play\.| It still needs .*?(\(look for Kerosene\)|ViceHook comes with it)\.)?|was installed already\. Nothing had to be changed\.)");  // what the big words say already
    internal void Home() {
        shown = Face(now); bool playing = now.GameRuns && now.Next == Step.Play, gone = removed && now.Have == null && now.Next == Step.Install && !now.Stuck, busy = job != null, after = !busy && sent != "" && !now.GameRuns && !now.Busy, wait = busy || after && held.IsRunning, did = won != "" && now.Have != null && (now.Next == Step.Play || now.Has("parts")) && !busy && !after && !now.GameRuns && !now.Busy && !saidBad; big = null; waited = null; Button which = null;  // busy: Play is at work, the only work that shows on this page
        var all = new StackPanel(); all.Children.Add(Head_(!busy));
        var head = T(busy ? "One moment" : after ? TryOut ? TryOutText : sent : gone ? "Rykers Mod is removed" : did ? "\u2713  It worked. Rykers Mod " + won + " is installed." : now.Head, did ? 32 : 26, did ? Yes : Light, true); Live(head); AutomationProperties.SetHeadingLevel(head, AutomationHeadingLevel.Level1); all.Children.Add(head);
        var sub = T(busy ? step : after ? TryOut ? "Nothing in this copy touches your real game, mods or saves." : sent == Work.Starting ? "Don't close anything. For a minute or longer you may see nothing, or only black." : sent == Work.InLauncher ? "Your saves are copied and the mod is installed. The game starts from there." + (now.Rdna && now.Other != null ? " Start Vodka-RDNA there, not Vodka." : "") : "I found no launcher for your Vodka on this PC. Your saves are copied and the mod is installed." : gone ? "You can delete the folder of this app now. The copies of your saves stay in Documents, GTA6 save backups. Want it back later? Press Install again." : did ? now.Next == Step.Play ? "Now press Play, the big button below." : "One more step. " + now.Sub : now.Sub, did ? 20 : 16, did ? Light : Dim); sub.Margin = new Thickness(0, 2, 0, 12); all.Children.Add(sub); if (busy) { stepText = sub; Live(sub); }
        TextBlock next = null; if (did || renamed && !busy) { next = T(did ? OpenNext(now.Pack.Called) : NewName, 16, Light); next.Margin = new Thickness(0, 0, 0, 12); Live(next); all.Children.Add(next); }  // else people take this app for an installer only
        if (playing && !after && now.Loading != null) { waited = T(Waited(now.Loading.Value), 16, Light); waited.Margin = new Thickness(0, 0, 0, 12); all.Children.Add(waited); }
        string rest = did ? Plain.Replace(said, "").Trim() : said;
        if (!did && next != null) Dispatcher.BeginInvoke(DispatcherPriority.Background, new Action(() => Tell(next)));
        if (did && rest == "") Dispatcher.BeginInvoke(DispatcherPriority.Background, new Action(() => { Tell(head); if (next != null) Tell(next); }));
        if (rest != "") { var t = T(rest, 16, saidBad ? No : saidLook ? Care : Yes); t.Margin = new Thickness(0, 0, 0, 12); Live(t); all.Children.Add(t); Dispatcher.BeginInvoke(DispatcherPriority.Background, new Action(() => Tell(t))); }
        if (Reports && !busy && !after) {
            DateTime? crash = RykersReport.Facts.CrashAt(ReportFrom()); bool fell = crash.HasValue && crash > DateTime.Now.AddDays(-1) && memory["crash"] != "" + crash.Value.Ticks && !now.GameRuns;
            if (fell) all.Children.Add(T("It looks like the game crashed. Do you want to tell us?", 16, Light));
            if (fell || failed != null) {
                var w = new WrapPanel { Margin = new Thickness(0, 4, 0, 10) }; Action seen = () => { failed = null; if (crash.HasValue) memory["crash"] = "" + crash.Value.Ticks; };
                w.Children.Add(Btn("Report this", () => { ReportBug(); seen(); Home(); }, false, "Report this. You see everything first, and nothing is sent by itself")); w.Children.Add(Btn("No, thanks", () => { seen(); Home(); })); all.Children.Add(w);
            }
        }
        if (busy || after || !playing && !now.Stuck && !gone) { string word = wait ? doing : after ? Again : now.Word; big = Btn(word, after ? Play : (Action)Big, true, busy || after ? word : word + ". " + now.Head); big.IsEnabled = !wait; big.IsDefault = true; big.HorizontalAlignment = HorizontalAlignment.Stretch; all.Children.Add(big); }
        if (now.Which && now.Pack.Trouble == null && !busy && !after && !playing) foreach (bool amds in new[] { false, true }) {  // two of the same size: neither is the app's advice
            string mine = amds == now.Rdna ? now.Mods : now.OtherMods, called = amds ? Rdna.Name : "Vodka"; var b = Btn(called, () => Take(mine, called), true, called + ". This is the one I play with"); b.HorizontalAlignment = HorizontalAlignment.Stretch; b.Margin = new Thickness(0, 0, 0, 10); all.Children.Add(b); if (!amds) which = b;
        }
        if (now.Next == Step.Play && now.Have != null && !now.Busy) { var t = T(KeysHere + (now.NoMaps == "" ? "\n" + Maps : ""), 15, Light); all.Children.Add(new Border { Child = t, Background = Contrast ? null : Panel_, CornerRadius = new CornerRadius(4), Padding = new Thickness(12, 6, 12, 7), Margin = new Thickness(0, 9, 0, 0) }); }
        bool fine = now.Have != null && now.Rows.All(r => r.Mark == Mark.Yes || r.Mark == Mark.Info);
        if (fine) { var c = Btn("\u2713  All " + now.Rows.Count + " checks are fine. " + (checks ? "Hide them" : "Show them"), () => { checks = !checks; Home(); }, false, "All " + now.Rows.Count + " checks are fine. " + (checks ? "Hide them" : "Show them")); c.HorizontalAlignment = HorizontalAlignment.Left; c.Margin = new Thickness(0, 12, 0, 0); all.Children.Add(c); }
        if (!fine || checks) { var list = new StackPanel { Margin = new Thickness(0, 12, 0, 4) }; foreach (Row r in now.Rows) list.Children.Add(Line(r)); all.Children.Add(list); }
        var wrong = now.Problems.Where(x => !(x.Id == "pack" && now.Have == null) && !((x.Id == "parts" || x.Id == "missed") && now.Sub.StartsWith(x.Text)) && !(x.Id == "which" && now.Which) && !(x.Id == "maps" && now.NoMaps != "" && now.Sub.Contains(now.NoMaps))).ToList();
        if (wrong.Count > 0) {
            var t = T(now.Next == Step.Play || !wrong.Any(x => x.Mine) && now.Next != Step.Fix ? "Good to know" : "What is wrong", 16, Light, true); t.Margin = new Thickness(0, 10, 0, 4); AutomationProperties.SetHeadingLevel(t, AutomationHeadingLevel.Level2); all.Children.Add(t);
            foreach (Problem x in wrong) { var q = T(x.Text, 15, Light); q.Margin = new Thickness(0, 0, 0, 6); all.Children.Add(q); }
        }
        var small = new WrapPanel { Margin = new Thickness(0, 12, 0, 0) }; bool parts = now.Has("parts"), free = !now.GameRuns && !now.Busy; Action<string, Action> add = (s, a) => small.Children.Add(Btn(s, a));
        if (busy) { add("Stop", StopIt); all.Children.Add(small); head.Focusable = true; head.FocusVisualStyle = null; Show(WithStory(all), null, head); return; }
        if (gone) add("Install again", () => Do("Installing", w => w.Install()));
        if (now.Have != null && now.Next != Step.Play && now.CanPlay && !after) add(parts ? "Play without the mod" : "Play anyway", PlayAnyway);
        if (now.Word != "Find vodka.exe" && (now.Rows.Any(r => r.Button == "folder") || now.Problems.Any(x => x.Button == "folder") || parts)) add("Find vodka.exe", Choose);
        if (now.Other != null && !now.Which && free) add("Use " + now.Other, () => Take(now.OtherMods, now.Other));
        if (now.Has("vodkas") || now.Has("which") && !now.Which) add("Keep this Vodka", () => { work_.Looker.Pick(now.Mods); Say_("Good. I remember that this is the Vodka you play with."); Refresh(); });
        if (now.Word != "Open launcher" && !now.Stuck && (parts && now.ByLauncher || now.NotTested || now.Has("missed"))) add("Open launcher", OpenLauncher);
        if (p.Page != "" && (now.NotTested || now.Pack.Trouble != null || now.Offline)) add("Open download page", () => Shell.Open(p, p.Page));
        if (now.Have != null && (now.Next != Step.Fix || after) && free) add("Fix", Fix_);
        if (now.CanGoBack && now.Have != null && free) add("Undo last update", () => Ask("Undo the last update?", "The mod becomes what it was before the last install or update. Your saves are copied first and stay as they are.", "Undo it", () => Do("Undoing the last update", w => w.GoBack())));
        if (!now.Offline && free) add("Look for updates", () => Do("Looking for updates", w => w.Update()));
        add("Show my save backups", () => { Directory.CreateDirectory(p.SaveCopies); Shell.Open(p, p.SaveCopies); });
        add("What's new", () => Read("What's new", News()));
        add("Report a bug", () => { if (Reports) ReportBug(); else ReportPage(""); });
        if (movie.Has) add("Background video: " + (movie.On ? "on" : "off"), () => { movie.On = !movie.On; Home(); Move(); });
        if ((now.Have != null || now.Strays.Count > 0) && !now.Busy) add("Remove", () => Ask("Take Rykers Mod out?", "Your saves and everything you built stay. Want it back later? Press Install again.", "Remove", () => Do("Removing", w => w.Remove())));
        all.Children.Add(small);
        if (wait) { head.Focusable = true; head.FocusVisualStyle = null; } Show(WithStory(all), null, wait ? (UIElement)head : big ?? which);
    }
    Border Line(Row r) {
        string word = r.Mark == Mark.Yes ? "yes" : r.Mark == Mark.Care ? "look here" : r.Mark == Mark.Info ? "not yet" : "no";
        var g = new Grid(); g.ColumnDefinitions.Add(new ColumnDefinition { Width = new GridLength(34) }); g.ColumnDefinitions.Add(new ColumnDefinition());
        var m = new TextBlock { Text = r.Mark == Mark.Yes ? "\u2713" : r.Mark == Mark.Care ? "!" : r.Mark == Mark.Info ? "\u2022" : "\u2717", FontFamily = new FontFamily("Segoe UI Symbol"), FontSize = 20, FontWeight = FontWeights.Bold, Foreground = r.Mark == Mark.Yes ? Yes : r.Mark == Mark.Care ? Care : r.Mark == Mark.Info ? Dim : No, TextAlignment = TextAlignment.Center, Width = 22, HorizontalAlignment = HorizontalAlignment.Left };
        var t = new StackPanel(); t.Children.Add(T(r.Name, 16, Light, true)); t.Children.Add(T(r.Text, 15, Dim)); Grid.SetColumn(t, 1); g.Children.Add(m); g.Children.Add(t);
        AutomationProperties.SetName(m, word);
        var b = new Border { Child = g, BorderBrush = Rule, BorderThickness = new Thickness(0, 1, 0, 0), Padding = new Thickness(0, 7, 0, 8) }; return b;
    }
    void ShowWork(string what, string wait = null) {  // `wait`: nothing is done yet, because the game or the launcher is still at work
        bool game = wait != null && wait.StartsWith("The game"); stepText = null; bar = null;
        var all = new StackPanel(); all.Children.Add(Head_()); var h = T(wait == null ? what : game ? "Close the game to go on" : "Your launcher is still updating Vodka", 26, Light, true); AutomationProperties.SetHeadingLevel(h, AutomationHeadingLevel.Level1); all.Children.Add(h);
        var t = T(wait == null ? step : game ? "Save first. I start by myself when it's closed." : "I start by myself when it is done.", 16, Dim); t.Margin = new Thickness(0, 6, 0, 16); Live(t); all.Children.Add(t);
        if (wait == null) { stepText = t; bar = new ProgressBar { Height = 12, Minimum = 0, Maximum = 1, Foreground = Sand, Background = Panel_, BorderBrush = Edge, BorderThickness = new Thickness(1), IsIndeterminate = done < 0, Value = Math.Max(0, done) }; AutomationProperties.SetName(bar, "How far it is"); all.Children.Add(bar); }
        var c = Btn(wait == null ? "Stop" : "Cancel", StopIt, false, wait == null ? "Stop, and leave everything as it was" : "Cancel. Nothing was changed"); c.Margin = new Thickness(0, wait == null ? 20 : 4, 0, 0); c.HorizontalAlignment = HorizontalAlignment.Left; all.Children.Add(c);
        h.Focusable = true; h.FocusVisualStyle = null; Show(WithStory(all), null, h);  // not on Stop: one Enter too many must not stop it
    }
    void StopIt() {
        if (job == null || job.Cancel.IsCancellationRequested) return; job.Cancel.Cancel(); log.More("Stop was pressed.", By());
    }
    string[] By() { InputDevice d = InputManager.Current.MostRecentInputDevice; return new[] { (d == null ? "by a program, such as a screen reader" : "last input: " + d.GetType().Name) + (IsActive ? ", the window in front" : ", the window not in front") }; }
    internal void Ask(string head, string text, string yes, Action act) { Ask(head, text, yes, act, Home); }
    void Ask(string head, string text, string yes, Action act, Action no, string not = "Not now") {
        var all = new StackPanel(); all.Children.Add(Head_()); var h = T(head, 26, Light, true); AutomationProperties.SetHeadingLevel(h, AutomationHeadingLevel.Level1); all.Children.Add(h);
        var t = T(text, 16, Dim); t.Margin = new Thickness(0, 6, 0, 20); all.Children.Add(t); var w = new WrapPanel(); var n = Btn(not, no, false, not + ". " + head); n.IsCancel = true; w.Children.Add(Btn(yes, act, false, yes + ". " + text)); w.Children.Add(n); all.Children.Add(w); Show(all, no, n);
    }
    Button BackTo(StackPanel all) { var b = Btn("Back", Home); b.HorizontalAlignment = HorizontalAlignment.Left; b.IsCancel = true; all.Children.Add(b); return b; }
    internal void Read(string head, IEnumerable<string> lines) {  // "# " begins a small heading
        var all = new StackPanel(); all.Children.Add(Head_()); Button b = BackTo(all);
        var h = T(head, 26, Light, true); h.Margin = new Thickness(0, 6, 0, 6); AutomationProperties.SetHeadingLevel(h, AutomationHeadingLevel.Level1); all.Children.Add(h);
        foreach (string x in lines) { bool big_ = x.StartsWith("# "); var t = T(big_ ? x.Substring(2) : x, big_ ? 17 : 15, big_ ? Light : Dim, big_); t.Margin = new Thickness(0, big_ ? 12 : 0, 0, 6); if (big_) AutomationProperties.SetHeadingLevel(t, AutomationHeadingLevel.Level2); all.Children.Add(t); }
        Show(all, Home, b);
    }
    // Report a bug, public edition: the window of ReportWindow.cs. Nothing is sent from it. The other edition has its own way
    string failed; bool Reports { get { return edition.Name == "public"; } }
    internal RykersReport.Where ReportFrom() { return new RykersReport.Where { Mods = now.Mods, Larp = p.Larp, Launcher = p.Launcher, Data = p.DataPlaces().ToArray(), Desktop = Path.Combine(p.Docs, @"..\Desktop"), Edition = edition.Name, Hook = now.HookText, Menu = now.MenuText, Runner = now.RunnerVersion, Called = now.Rdna ? Rdna.Name : "Vodka", AppErrors = failed == null ? null : new[] { failed } }; }
    void ReportBug() {
        var from = ReportFrom(); log.Add("Report a bug is open. Nothing is sent from it: you post the text yourself, or you don't.");
#if TEST
        RykersReport.ReportWindow.Open(this, from, a => Shell.Open(p, a));
#else
        from.Desktop = Environment.GetFolderPath(Environment.SpecialFolder.DesktopDirectory); RykersReport.ReportWindow.Open(this, from, null);
#endif
    }
    // What goes into a bug report is shown before it goes anywhere. Nothing is sent from here: it is copied, and the page opens in the player's own browser
    internal void ReportPage(string note) {
        string text_ = Report(p, edition, now, log); var all = new StackPanel(); all.Children.Add(Head_()); Button b = BackTo(all);
        var h = T("Report a bug", 26, Light, true); h.Margin = new Thickness(0, 6, 0, 2); AutomationProperties.SetHeadingLevel(h, AutomationHeadingLevel.Level1); all.Children.Add(h);
        var t = T((p.Bugs != "" ? "1. Copy the report below. 2. Open the bug page, paste it there, and say what you did and what happened." : "Copy the report below and paste it where you got this download. Say what you did and what happened.") + " Bug reports can be read by everyone. This one holds no names, folders or addresses: have a look.", 16, Dim); t.Margin = new Thickness(0, 0, 0, 12); all.Children.Add(t);
        var w = new WrapPanel(); Button copy = Btn("Copy report", () => { Paste_(text_, p.Bugs != "" ? "Copied. Now press Open bug page." : "Copied. Now paste it where you got this download."); string s = said; Say_(""); ReportPage(s); }); w.Children.Add(copy); if (p.Bugs != "") w.Children.Add(Btn("Open bug page", () => Shell.Open(p, p.Bugs))); all.Children.Add(w);
        if (note != "") { var q = T(note, 16, note.StartsWith("Copied") ? Yes : No); q.Margin = new Thickness(0, 2, 0, 8); Live(q); all.Children.Add(q); }
        var box = new TextBox { Text = text_, IsReadOnly = true, IsReadOnlyCaretVisible = true, TextWrapping = TextWrapping.Wrap, FontSize = 14, Height = 260, Background = Panel_, Foreground = Light, BorderBrush = Rule, BorderThickness = new Thickness(1), Padding = new Thickness(8, 6, 8, 6), VerticalScrollBarVisibility = ScrollBarVisibility.Auto, SelectionBrush = Sand, Margin = new Thickness(0, 4, 0, 0) }; AutomationProperties.SetName(box, "The report"); all.Children.Add(box);
        Show(all, Home, copy);
    }

    // ---- What the buttons do ----
    void Big() {
        if (now.Word == Looker.Find) Choose();
        else if (now.Next == Step.Install) Do("Installing", w => w.Install());
        else if (now.Next == Step.Update) Do("Updating", w => w.Update());
        else if (now.Next == Step.Fix) Fix_();
        else if (now.NotTested && !now.Tried) TryIt();
        else Play();
    }
    internal static string Fixing(Work w) {
        Work.Fixed f = w.Fix(); string did = string.Concat(f.Done.Select(x => x + " "));
        if (f.Launcher) {
            bool open; try { open = w.OpenLauncher(); } catch (Win32Exception) { open = false; }
            if (open) return did + "Your launcher is open. Install " + f.Need + " there (look for Kerosene), then come back here.";
            if (f.Dead) { w.Talk.Bad = true; return did + "Kerosene has to be installed in your launcher, and I can't find that. Press Open launcher and show me where it is."; }
            w.Talk.Bad = true; return did + f.Need + (f.Need.Contains(" and ") ? " are" : " is") + " missing, and I can't find your launcher. Press Open launcher and show me where it is.";
        }
        if (f.OnlyNew) { w.Talk.Warn = true; return did + "All files of Rykers Mod are fine. Only your Vodka or your mod loader isn't tested yet: look for a newer Rykers Mod." + w.Looker.Look(null).NoMaps; }
        if (f.Left.Count > 0) { w.Talk.Warn = true; return did + "Something is left that I can't put right by myself. See below."; }
        return f.Done.Count == 0 ? "I checked everything. Nothing is wrong." : did.Trim();
    }
    void Fix_() { Do("Fixing", Fixing); }
    void TryIt() {
        string key = now.TryKey; Ask("Try it anyway?", string.Join(" and ", now.New) + (now.New.Count == 1 ? " wasn't" : " weren't") + " tested with this Rykers Mod yet. The mod may not show up, or the game may close. Your saves are copied first.", "Try it", () => { memory["tried"] = key; Play(); });
    }
    void PlayAnyway() {
        if (now.Has("parts")) Ask("Play without the mod?", now.Problems.First(x => x.Id == "parts").Text + " Until then the mod can't load, and you see plain GTA. Your saves are copied first.", "Play", Play);
        else if (now.NotTested && !now.Tried) TryIt();
        else if (now.Next == Step.Fix) Ask("Play before it is fixed?", "Something is wrong with the mod's files. It may not show up, or the game may close. Your saves are copied first.", "Play", Play);
        else Play();
    }
    void Play() { Do("Starting the game", w => w.Play(), work_.HowToStart().Unsure != null ? "Opening your launcher..." : "Starting the game..."); }
    Action answer;  // a question is open that work waits for: the answer is no
    void Do(string what, Func<Work, string> act, string word = "") {
        if (job != null) return;
        log.More(what + ": a button was pressed.", By()); Say_(""); removed = renamed = false; won = ""; Started.Reset(); held.Reset(); sent = ""; doing = word; step = word == "" ? "" : "Copying your saves..."; done = -1; var j = job = new Job(); turned.Restart(); if (what == "Updating") movie.Let(); Move();  // an update may bring other files for it
        Action<string> show = s => { if (word != "" && s == null) Home(); else ShowWork(what, s); };
        Action<Action> ui = a => Dispatcher.BeginInvoke(a);
        j.Say = s => ui(() => { step = s; done = -1; if (stepText != null) { stepText.Text = s; Tell(stepText); } if (bar != null) bar.IsIndeterminate = true; });
        j.Waiting = s => ui(() => { if (job != j || answer != null) return; step = "It is closed. Going on..."; show(s); });
        j.Progress = x => ui(() => { done = x; if (bar != null) { bar.IsIndeterminate = false; bar.Value = x; } });
        j.NoSaves = () => {
            using (var ok = new ManualResetEvent(false)) {
                bool go = false; ui(() => { if (j.Cancel.IsCancellationRequested) return; Action no = () => { if (answer == null) return; log.More("The answer is Stop.", By()); answer = null; show(null); ok.Set(); }; answer = no; log.Add("I found no saves, and asked."); Ask(NoSaves_, NoSavesText, "Go on", () => { answer = null; go = true; show(null); ok.Set(); }, no, "Stop"); });
                WaitHandle.WaitAny(new[] { ok, j.Cancel.Token.WaitHandle }); return go;
            }
        };
        show(null);
        Task.Factory.StartNew(() => act(new Work(p, edition, memory, log, j)), TaskCreationOptions.LongRunning).ContinueWith(t => {
            job = null; stepText = null; bar = null; answer = null; turned.Restart(); if (what == "Updating") movie.Again();
            failed = t.IsFaulted && !j.Cancel.IsCancellationRequested ? what + ": " + Say.Why(t.Exception.GetBaseException()) : null;
            if (t.IsFaulted) Say_(Say.Why(t.Exception.GetBaseException()), true); else if (word != "") { sent = t.Result; held.Restart(); } else Say_(t.Result, j.Bad, j.Warn);
            renamed = j.Renamed; removed = what == "Removing" && !t.IsFaulted; won = !t.IsFaulted && !j.Bad ? System.Text.RegularExpressions.Regex.Match(t.Result, @"\A(?:Rykers Mod|Version) (\d+\.\d+\.\d+) (?:is|was) installed").Groups[1].Value : "";
            if (sent == Work.Starting) Started.Restart();
            if (closing) { Close(); return; }
            Refresh();
        }, TaskScheduler.FromCurrentSynchronizationContext());
    }
    public const string NoSaves_ = "I found no saves", NoSavesText = "Never played yet? Press Go on. Played before? Press Stop and ask us: I looked in every place I know, and they aren't there.";
    void Take(string mods, string called) { work_.Looker.Pick(mods); Say_("Good. From now on this app looks after " + called + ". In the other one nothing was changed."); Refresh(); }
    void Choose() {  // a file, not a folder: vodka.exe is easy to know, and the folder follows from it
        var d = new Microsoft.Win32.OpenFileDialog { Title = "Pick the file vodka.exe", Filter = "Vodka (vodka.exe)|vodka.exe;larp.exe", CheckFileExists = true }; if (now != null && now.Guess != null) d.InitialDirectory = now.Guess;
        if (d.ShowDialog(this) != true) return;
        try { work_.Looker.Pick(Looker.FromPick(d.FileName)); Say_("Thank you. I found your game."); } catch (Stop e) { Say_(e.Message, true); }
        Refresh();
    }
    void Opened() { Say_("Your launcher is open." + (now.Has("parts") && now.ByLauncher ? " Look for Kerosene there and install it, then come back here." : now.Has("missed") ? " Look for Kerosene there and install it. Then come back here and press Fix." : "")); Home(); }
    void OpenLauncher() {
        try { if (work_.OpenLauncher()) { Opened(); return; } } catch (Win32Exception) { }
        var d = new Microsoft.Win32.OpenFileDialog { Title = "Show me your launcher", Filter = "Launcher (*launcher*.exe)|*launcher*.exe", CheckFileExists = true };
        if (d.ShowDialog(this) != true) return;
        memory["launcher"] = d.FileName; try { if (work_.OpenLauncher()) { Opened(); return; } Say_(work_.NotThis(d.FileName), true); } catch (Win32Exception) { Say_("Windows couldn't open the launcher.", true); }
        Refresh();
    }
    void Paste_(string s, string done_) { try { Clipboard.SetText(s); Say_(done_); } catch (System.Runtime.InteropServices.COMException) { Say_("Another program holds the clipboard. Try again.", true); } }
    public static string Report(Place p, IEdition edition, Status s, Log log) {
        return log.Clean("Rykers Mod report\r\nApp " + Built.Version + " (" + edition.Name + "), Windows " + Environment.OSVersion.Version + (Environment.Is64BitOperatingSystem ? ", 64 bit" : "") + "\r\n" + Program.Text(s).Replace("\n", "\r\n") + "\r\n\r\nThe last lines of the log:\r\n" + string.Join("\r\n", log.Last(60)) + "\r\n");
    }
    IEnumerable<string> News() {
        if (offer != null && now != null && now.Next == Step.Update && offer.Notes.Count > 0) { yield return "# New in " + offer.Version; foreach (string n in offer.Notes) yield return n; }
        string t = null; try { string f = Path.Combine(p.Pack, @"files\WHATS NEW.txt"); if (File.Exists(f) && new FileInfo(f).Length < 1 << 20) t = File.ReadAllText(f); } catch (IOException) { } catch (UnauthorizedAccessException) { }
        if (t == null) { yield return "The list of what is new came with your download: the file WHATS NEW.txt in the folder files."; yield break; }
        foreach (string x in Points(t)) yield return x;
    }
    // A line with a version is a heading; "- " begins a point, at the edge or further in; every other line goes on with the point before it. A title above the first version is left out
    internal static IEnumerable<string> Points(string t) {
        string line = ""; bool any = false;
        foreach (string x in t.Replace("\r", "").Split('\n').Concat(new[] { "" })) {
            string y = x.Trim(); bool point = y.StartsWith("- "), version = System.Text.RegularExpressions.Regex.IsMatch(x, @"^\d+\.\d+");
            if (line != "" && (y == "" || point || version)) { yield return line; line = ""; }
            if (version) { any = true; yield return "# " + y; } else if (y != "" && (any || point)) line = point ? y : line == "" ? y : line + " " + y;
        }
    }
    IEnumerable<string> Help() {
        string data_ = p.DataPlaces()[0]; if (Files.SameFolder(data_, Path.Combine(p.Larp, "data"))) data_ = "%LOCALAPPDATA%\\larp\\data";  // where the runner on this PC has them
        return new[] {
            "# How to play", "Press Install, then Play. This app also starts your game: open it again each time you want to play. " + Keys, French ? OnFrench + " All keys: the menu, Options, Help." : "All keys: Q, Options, Help.", Maps + " They work with Vodka 0.8.1 only, for now.",
            "The game needs a minute or longer to start, and nothing may show in that time. Don't close anything: this window says when it is still loading.",
            "Play here uses the wide screen, resolution, window, HDR and frame rate you set for Vodka in Americas Launcher. Other settings there don't count here. Need them? Start the game from your launcher: the mod is there too.",
            "Black bars left and right? Turn on Ultrawide for Vodka in your launcher, then press Play again.",
            "# Your story", "Nothing you do in sandbox is saved in your story. Your story saves are locked away until you go back.",
            "Stay in your story: press * (Shift + 8, or * on the number pad) while it counts down from 3. Never want it by itself? Q, Options, Start In Sandbox: Off.",
            "Go back to your story: Q, Options, Back To Story Mode, or press * twice. Then load your newest save, at the top of the list, and press * when it asks.",
            "Did you play your story for a while first? Then sandbox doesn't start by itself. Save, then press * twice.",
            "# It doesn't work", "Close the game and press Fix. It puts missing or changed files back, or says in one line what to do.",
            "Did Vodka get an update? This app says so if the mod wasn't tested with it yet. Then look for a newer Rykers Mod.",
            "Still no luck? Press Report a bug. You see the report before you copy it.",
            "# My saves", "Before anything is changed, your saves are copied to Documents, GTA6 save backups, and the copy is checked. Your saves themselves are only ever read.",
            "# If a save is ever gone", "1. Close the game. 2. Press Show my save backups and open the newest folder from before it was gone. In it is a folder whose name is a row of letters and numbers.",
            "3. Press the Windows key and R, type " + data_ + " and press Enter. Open the folder with the same name.",
            "4. Rename the folder saves there to saves old. Don't delete it. 5. Copy the folder saves from the backup to this place. Start the game.",
            "# Update, undo, remove", "A newer version: this app looks for one each time you open it. Press Update. Or get the new download, unzip it, and double-click " + Pack.App + " in the new folder. Undo last update puts the version from before back.",
            "Remove takes only the mod's own files out. Your saves and what you built stay.",
            "# What I never do", "I never download, replace or change the game, Vodka, ViceHook or Kerosene. If one of those is missing, I open the launcher that is on your PC already. I start nothing with Windows, need no administrator, and send nothing about you anywhere.",
            "# Without this app", "The folder \"If the app does not work\" in the download has the same as files to double-click. GO BACK TO THE VERSION BEFORE can also put your saves back, from the copies this app makes.",
            "# For experts", "Windows shows a warning for programs it doesn't know yet, and this one has no paid certificate. Click More info, then Run anyway, but only if you got it from our page. The page where you got the download shows the SHA-256 of the file, to compare. If your virus scanner stops it, leave the scanner on and tell us what it said." }.Concat(edition.Help);
    }
#if TEST
    [ThreadStatic] internal static bool TryOut; const string TryOutText = "This is the try-out copy. There is no game here. In the real app your game starts now.";  // the copy to click through by hand
    internal void SetSent(Status s, string word, string head, bool wait) { now = s; doing = word; sent = head ?? ""; job = head == null ? new Job() : null; step = "Copying your saves..."; held.Reset(); if (wait) held.Start(); Home(); job = null; } internal void Free_() { Free(); } internal string Sent_ { get { return sent; } } internal bool Renamed_ { set { renamed = value; } }
    [ThreadStatic] internal static double Letters = 0; internal static Color[] Shapes_ { get { return new[] { Back, Panel_, Edge, Sand, Ink, Light }.Select(b => ((SolidColorBrush)b).Color).ToArray(); } } internal string Said_ { get { return said; } } internal bool SaidBad_ { get { return saidBad; } } internal ScrollViewer Scroll_ { get { return scroll; } } internal Status Now_ { get { return now; } } internal void Turn(Status s) { var was = now; now = s; Turned(was, true); Home(); } internal void Removed_() { removed = true; Home(); } internal void Won_(Status s, string say, string v) { now = s; Say_(say); won = v; Home(); won = ""; } internal void SetWait(string what, string wait) { job = new Job(); ShowWork(what, wait); job = null; } internal void Report_() { ReportPage(""); }
    internal double LogHeight_ { get { return under.Visibility == Visibility.Visible ? text.ActualHeight : 0; } } internal double PageHigh_ { get { return page.DesiredSize.Height; } }
    internal string Double_() { turned.Reset(); Action press = () => fold.RaiseEvent(new RoutedEventArgs(System.Windows.Controls.Primitives.ButtonBase.ClickEvent)); bool was = under.Visibility == Visibility.Visible; press(); press(); return was + " " + (under.Visibility == Visibility.Visible); }
    [System.Runtime.InteropServices.DllImport("user32")] static extern IntPtr GetForegroundWindow(); [System.Runtime.InteropServices.DllImport("user32")] static extern IntPtr SendMessage(IntPtr h, int m, IntPtr a, IntPtr b);
    public static int AutoClose, Film = -1; [System.Runtime.InteropServices.DllImport("user32")] static extern int GetWindowLong(IntPtr h, int n); [System.Runtime.InteropServices.DllImport("user32")] static extern int SetWindowLong(IntPtr h, int n, int v);
    internal Movie Movie_ { get { return movie; } } internal void Behind(BitmapSource b) { movie.Put(b); Ground(); } internal static Color[] Words_ { get { return new[] { Light, Dim, Yes, Care, No }.Select(b => ((SolidColorBrush)b).Color).ToArray(); } } internal static Color Sheet_ { get { return ((SolidColorBrush)Sheet).Color; } }
    internal bool[] TwoStops() { step = ""; job = new Job(); turned.Restart(); ShowWork("Installing", null); var s = All_(page).OfType<Button>().First(b => AutomationProperties.GetName(b).StartsWith("Stop")); Action press = () => s.RaiseEvent(new RoutedEventArgs(System.Windows.Controls.Primitives.ButtonBase.ClickEvent)); press(); bool a = job.Cancel.IsCancellationRequested; Thread.Sleep(550); press(); bool b2 = job.Cancel.IsCancellationRequested; job = null; return new[] { a, b2 }; }
    static IEnumerable<DependencyObject> All_(DependencyObject o) { foreach (object c in LogicalTreeHelper.GetChildren(o)) { var d = c as DependencyObject; if (d == null) continue; yield return d; foreach (var x in All_(d)) yield return x; } }
    internal void Set(Status s, string say, bool bad) { now = s; said = say; saidBad = bad; Home(); }
    internal void SetWork(string what, string text, double at) { step = text; done = at; job = new Job(); ShowWork(what); if (at < 0) { bar.IsIndeterminate = false; bar.Value = .35; } job = null; }
    internal void SetNoSaves() { Ask(NoSaves_, NoSavesText, "Go on", Home, Home, "Stop"); }
    internal void Play_(IEnumerable<Entry> e, bool more) { lines.AddRange(e); withDetails = more; Fold(); Fill(); } internal string StoryText { get { return text.Text; } }
    internal void PressBig() { Big(); } internal string Failed { set { failed = value; } }
    internal bool PressOne(string name) { var b = All_(page).OfType<Button>().FirstOrDefault(x => AutomationProperties.GetName(x).StartsWith(name)); if (b != null) b.RaiseEvent(new RoutedEventArgs(System.Windows.Controls.Primitives.ButtonBase.ClickEvent)); return b != null; }  // not Report itself: that opens a window
    internal IEnumerable<string> NewsText() { return News(); } internal IEnumerable<string> HelpText() { return Help(); }
#else
    const bool TryOut = false; const string TryOutText = "";
#endif
}

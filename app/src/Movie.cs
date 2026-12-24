// The silent video behind the window, or a still picture where that can't play. Two files in files\, background.mp4 and still.jpg, used only if they are, byte for byte,
// what the maker signed. Nothing depends on them: without them the ground is plain, and every button works the same.
using System;
using System.IO;
using System.Runtime.InteropServices;
using System.Threading.Tasks;
using System.Windows;
using System.Windows.Automation;
using System.Windows.Controls;
using System.Windows.Media;
using System.Windows.Media.Imaging;

sealed class Movie : Grid {
    public const string Film = @"files\background.mp4", Still = @"files\still.jpg";
    readonly Memory memory; readonly Log log; readonly Image still = new Image { Stretch = Stretch.UniformToFill, HorizontalAlignment = HorizontalAlignment.Center, VerticalAlignment = VerticalAlignment.Center };
    readonly Border dark = new Border { Background = new SolidColorBrush(Color.FromArgb(0x73, 0, 0, 0)), Visibility = Visibility.Collapsed };
    MediaElement film; string file; bool looking, broken; public int Rounds;
    public event Action Changed = () => { };
    public Movie(Memory m, Log l) { memory = m; log = l; IsHitTestVisible = false; ClipToBounds = true; Focusable = false; AutomationProperties.SetName(still, ""); Children.Add(still); Children.Add(dark); }

    public bool On { get { return memory["video"] != "off"; } set { memory["video"] = value ? "" : "off"; if (!value) Let(); } }
    public bool Has { get { return file != null && !broken; } }              // is there a video to switch on or off?
    public bool Seen { get { return still.Source != null || film != null; } }  // is there anything behind the words?
    public bool Plays { get; private set; }

    static string Whole(Pack k, string name) {  // the file, if the signed list has it and it is that file
        string hash; if (k == null || !k.Rest.TryGetValue(name, out hash)) return null; string f = Path.Combine(k.Root, name); return Files.TryHash(f) == hash ? f : null;
    }
    public static string[] Find(Pack k) { return new[] { Whole(k, Film), Whole(k, Still) }; }
    public void Look(Pack k) {  // reads both files once, beside everything else
        if (looking || SystemParameters.HighContrast) return; looking = true;
        Task.Factory.StartNew(() => {
            string[] f = Find(k); BitmapImage b = null;
            if (f[1] != null) try { b = new BitmapImage(); b.BeginInit(); b.CacheOption = BitmapCacheOption.OnLoad; b.UriSource = new Uri(f[1]); b.DecodePixelWidth = 1280; b.EndInit(); b.Freeze(); } catch (Exception) { b = null; }  // a picture that can't be read is no reason for anything
            return Tuple.Create(f[0], b);
        }).ContinueWith(t => { if (t.IsFaulted) { var none = t.Exception; return; } file = t.Result.Item1; if (t.Result.Item2 != null) Put(t.Result.Item2); Changed(); }, TaskScheduler.FromCurrentSynchronizationContext());
    }
    public void Again() { Let(); looking = false; broken = false; file = null; }
    public void Put(BitmapSource b) { still.Source = b; dark.Visibility = Visibility.Visible; }

    [StructLayout(LayoutKind.Sequential)] struct Power { public byte Line, Battery, Percent, Saver; public int Left, Full; }
    [DllImport("kernel32")] static extern bool GetSystemPowerStatus(out Power p);
    static bool Calm() { Power s; return !SystemParameters.ClientAreaAnimation || SystemParameters.IsRemoteSession || GetSystemPowerStatus(out s) && s.Saver == 1; }  // Windows is asked for less movement, or the power or the line is short

    // Called whenever something changes: may it move now?
    public void Go(bool may) {
        if (file == null || broken) return;
        if (!may || !On || Calm()) { if (film != null && Plays) { film.Pause(); Plays = false; } return; }
        if (Plays) return;
        try {
            if (film == null) {
                film = new MediaElement { LoadedBehavior = MediaState.Manual, UnloadedBehavior = MediaState.Manual, IsMuted = true, Volume = 0, Stretch = Stretch.UniformToFill, HorizontalAlignment = HorizontalAlignment.Center, VerticalAlignment = VerticalAlignment.Center, Opacity = 0, Focusable = false };
                MediaElement mine = film;
                film.MediaOpened += (s, e) => { if (film == mine) { mine.Opacity = 1; dark.Visibility = Visibility.Visible; } };
                film.MediaEnded += (s, e) => { if (film == mine) { ++Rounds; mine.Position = TimeSpan.Zero; mine.Play(); } };  // it begins and ends in black, so nothing is seen of the turn
                film.MediaFailed += (s, e) => { if (film == mine) Fail(e.ErrorException); };
                Children.Insert(1, film); film.Source = new Uri(file);
            }
            film.Play(); Plays = true;
        } catch (Exception e) { Fail(e); }  // Windows without its media parts says so in more than one way
    }
    void Fail(Exception e) { broken = true; Let(); log.More("The video behind this window can't play here, so there is a picture. That changes nothing else.", new[] { e == null ? "no reason given" : e.GetType().Name }); Changed(); }
    public void Let() { Plays = false; if (film == null) return; MediaElement f = film; film = null; try { f.Close(); f.Source = null; } catch (Exception) { } Children.Remove(f); if (still.Source == null) dark.Visibility = Visibility.Collapsed; }  // and the file is free again
#if TEST
    public void Pretend(string f) { file = f; } public void NoParts() { Fail(new InvalidOperationException()); } public bool Broken { get { return broken; } }
    public void Near(double before) { if (film != null && film.NaturalDuration.HasTimeSpan && film.NaturalDuration.TimeSpan.TotalSeconds - film.Position.TotalSeconds > before) film.Position = film.NaturalDuration.TimeSpan - TimeSpan.FromSeconds(before); }
#endif
}

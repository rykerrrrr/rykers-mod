// ReportWindow.cs: the window of ReportMaker.cs. It shows the whole text first, in two boxes that can be changed. Then one button opens a new GitHub issue with
// exactly that filled in, in the player's own browser, and one only copies the text. Nothing is sent from here: posting is a press on GitHub's own page.
//   from the app:    RykersReport.ReportWindow.Open(this, where, null);      (APP-JOIN.md)
//   from the script: the same with nobody as the owner (make-script.ps1).    The third one opens the address; null: the player's own browser. Tests put their own there
using System;
using System.Collections.Generic;
using System.Diagnostics;
using System.IO;
using System.Linq;
using System.Runtime.InteropServices;
using System.Threading.Tasks;
using System.Windows;
using System.Windows.Automation;
using System.Windows.Controls;
using System.Windows.Input;
using System.Windows.Media;

namespace RykersReport {
public sealed class ReportWindow : Window {
    readonly Where at; readonly Action<string> open; Facts facts; List<Mark> asked = new List<Mark>();
    readonly RadioButton bug = new RadioButton(), idea = new RadioButton(); readonly TextBox words = new TextBox(), report = new TextBox(); readonly CheckBox log = new CheckBox();
    readonly TextBlock ask, said; readonly Button go, copy, yes, no; readonly WrapPanel posted = new WrapPanel();

    public static Action<string> Copy = s => Clipboard.SetText(s);  // tests put their own here
    public static void Open(Window owner, Where where, Action<string> open) {
        var w = new ReportWindow(where, open ?? Browser); if (owner != null) { w.Owner = owner; w.Icon = owner.Icon; w.WindowStartupLocation = WindowStartupLocation.CenterOwner; } w.ShowDialog();
    }
    static void Browser(string address) { if (address.StartsWith(Issue.New + "?", StringComparison.Ordinal)) using (Process.Start(new ProcessStartInfo(address) { UseShellExecute = true })) { } }

    static readonly bool Contrast = SystemParameters.HighContrast;  // the app's colours (Window.cs); Windows' own for who needs them
    static Brush B(string hex, Brush own) { if (Contrast) return own; var b = new SolidColorBrush((Color)ColorConverter.ConvertFromString(hex)); b.Freeze(); return b; }
    static readonly Brush Back = B("#15101D", SystemColors.WindowBrush), Sheet = B("#241B33", SystemColors.WindowBrush), Tile = B("#35284A", SystemColors.ControlBrush), Light = B("#F2ECFA", SystemColors.WindowTextBrush), Dim = B("#C2B7D3", SystemColors.WindowTextBrush),
        Sand = B("#D58CFF", SystemColors.HighlightBrush), Ink = B("#1C1126", SystemColors.HighlightTextBrush), Rule = B("#3A3150", SystemColors.WindowTextBrush), Good = B("#86C98A", SystemColors.WindowTextBrush), Bad = B("#F58E80", SystemColors.WindowTextBrush);
    static TextBlock T(string s, double size, Brush c, double above = 0, bool bold = false) { return new TextBlock { Text = s, FontSize = size, Foreground = c, TextWrapping = TextWrapping.Wrap, FontWeight = bold ? FontWeights.SemiBold : FontWeights.Normal, Margin = new Thickness(0, above, 0, 4) }; }
    static Button Btn(string s, Action act, bool main = false) {
        var b = new Button { Content = new TextBlock { Text = s, TextWrapping = TextWrapping.Wrap }, FontSize = main ? 18 : 15, FontWeight = main ? FontWeights.SemiBold : FontWeights.Normal, Padding = main ? new Thickness(18, 9, 18, 10) : new Thickness(12, 7, 12, 8), Margin = new Thickness(0, 10, 8, 0), BorderThickness = new Thickness(1), Cursor = Cursors.Hand };
        if (!Contrast) { b.Background = main ? Sand : Tile; b.Foreground = main ? Ink : Light; b.BorderBrush = Rule; b.MouseEnter += (x, e) => b.Foreground = Ink; b.MouseLeave += (x, e) => b.Foreground = main ? Ink : Light; }  // Windows' own light blue comes under the mouse
        AutomationProperties.SetName(b, s); b.Click += (x, e) => act(); return b;
    }
    void Box(TextBox t, string name, double high, int most) {
        t.AcceptsReturn = true; t.TextWrapping = TextWrapping.Wrap; t.VerticalScrollBarVisibility = ScrollBarVisibility.Auto; t.Height = high; t.FontSize = 14; t.Background = Sheet; t.Foreground = Light; t.CaretBrush = Light; t.BorderBrush = Rule; t.Padding = new Thickness(8, 6, 8, 6); t.MaxLength = most; t.SpellCheck.IsEnabled = false; AutomationProperties.SetName(t, name);
    }
    public ReportWindow(Where where, Action<string> how) {
        at = where; open = how; Title = "Report a bug - Rykers Mod"; Background = Back; Foreground = Light; FontFamily = new FontFamily("Segoe UI"); UseLayoutRounding = true;
        Width = Math.Min(660, SystemParameters.WorkArea.Width); Height = Math.Min(800, SystemParameters.WorkArea.Height); MinWidth = 380; MinHeight = 320; WindowStartupLocation = WindowStartupLocation.CenterScreen;
        var all = new StackPanel { Margin = new Thickness(26, 18, 26, 18) }; TextBlock head = T("Report a bug or an idea", 25, Light, 0, true); AutomationProperties.SetHeadingLevel(head, AutomationHeadingLevel.Level1); all.Children.Add(head);
        all.Children.Add(T("Reports go on GitHub, where everyone can read them. Nothing is sent by itself: here you see all of it, and you post it yourself on GitHub's page.", 15, Dim));
        var kinds = new WrapPanel { Margin = new Thickness(0, 8, 0, 0) }; bug.Content = "A bug"; idea.Content = "An idea or feedback"; foreach (RadioButton r in new[] { bug, idea }) { r.Foreground = Light; r.FontSize = 16; r.Margin = new Thickness(0, 0, 24, 0); r.VerticalContentAlignment = VerticalAlignment.Center; r.GroupName = "kind"; kinds.Children.Add(r); } bug.IsChecked = true; all.Children.Add(kinds);
        ask = T("", 15, Light, 10); all.Children.Add(ask); Box(words, "Your own words", 92, 4000); all.Children.Add(words);
        all.Children.Add(T("What goes along. Change it or delete lines if you like:", 15, Light, 12)); Box(report, "What goes along", 214, 20000); report.Text = "Looking..."; report.IsReadOnly = true; all.Children.Add(report);
        all.Children.Add(T("Please write no names, codes or addresses. What I know of those is taken out, but I can't know them all: look at the names of your addons too.", 13, Dim, 4));
        log.Content = new TextBlock { Text = "Also save the whole cleaned log as a file on my Desktop. It is never added by itself. If you attach it on GitHub, everyone can read and keep it, so look through it first.", TextWrapping = TextWrapping.Wrap, Foreground = Light, FontSize = 14 }; log.Margin = new Thickness(0, 6, 0, 0); AutomationProperties.SetName(log, ((TextBlock)log.Content).Text); all.Children.Add(log);
        var row = new WrapPanel(); go = Btn("Open GitHub with this filled in", () => Go(true), true); copy = Btn("Just copy the text", () => Go(false)); row.Children.Add(go); row.Children.Add(copy); all.Children.Add(row); go.IsEnabled = copy.IsEnabled = false;
        all.Children.Add(T("GitHub is the website where the mod lives. Posting there needs a free account, and your name there is shown beside the report. Without an account, copy the text and give it to somebody who has one.", 13, Dim, 4));
        said = T("", 15, Good, 10); AutomationProperties.SetLiveSetting(said, AutomationLiveSetting.Polite); all.Children.Add(said);
        yes = Btn("Yes, I posted it", Posted); no = Btn("Not yet", () => { posted.Visibility = Visibility.Collapsed; Say("All right. In the game, My Reports keeps them for the next time.", true); }); posted.Children.Add(yes); posted.Children.Add(no); posted.Visibility = Visibility.Collapsed; all.Children.Add(posted);
        Content = new ScrollViewer { Content = all, VerticalScrollBarVisibility = ScrollBarVisibility.Auto, Focusable = false };
        bug.Checked += (s, e) => Turn(); idea.Checked += (s, e) => Turn(); Turn(); PreviewKeyDown += (s, e) => { if (e.Key == Key.Escape) Close(); };
        Loaded += (s, e) => { words.Focus(); Task.Factory.StartNew(() => new Facts(at)).ContinueWith(t => { if (t.IsFaulted) { report.Text = ""; Say("I couldn't look at the logs. You can still write what happened.", false); facts = new Facts(new Where { Edition = at.Edition }); } else facts = t.Result; report.IsReadOnly = false; go.IsEnabled = copy.IsEnabled = true; Turn(); }, TaskScheduler.FromCurrentSynchronizationContext()); };
    }
    void Turn() { bool i = idea.IsChecked == true; ask.Text = i ? "What is your idea, or how was it for you?" : "What happened, and what were you doing?"; if (facts != null) report.Text = facts.Text(i).Replace("\n", "\r\n"); posted.Visibility = Visibility.Collapsed; Say("", true); }
    void Say(string s, bool good) { said.Text = s; said.Foreground = good ? Good : Bad; said.BringIntoView(); }
    static string Flat(string s) { return System.Text.RegularExpressions.Regex.Replace(s, @"\s+", " ").Trim(); }  // more or less room between words is no change

    static void Put(TextBox t, string s) { s = s.Replace("\n", "\r\n"); if (t.Text == s) return; t.SelectAll(); t.SelectedText = s; t.Select(0, 0); }  // as if typed, so that Ctrl+Z works
    void Go(bool github) {
        bool i = idea.IsChecked == true; var x = new Issue(facts, i, words.Text, report.Text);
        bool took = Flat(x.Words) != Flat(words.Text) || Flat(x.Report) != Flat(report.Text); if (took) { Put(words, x.Words); Put(report, x.Report); }
        if (took) { posted.Visibility = Visibility.Collapsed; Say("I changed or took out something that shouldn't be public. Look at it again, then press once more. If a word went that was harmless, Ctrl+Z in the box brings yours back: write it another way.", false); return; }  // what is opened is always what was seen
        if (x.Words == "" && facts.Of(i).Count == 0 && facts.FromApp.Count == 0) { Say(i ? "Write your idea in the first box." : "Write what happened in the first box. A few words are enough.", false); words.Focus(); return; }
        string more = "";
        try { if (!github || x.Cut) { Copy(x.Whole().Replace("\n", "\r\n")); if (x.Cut && github) more = " Not all of it fitted in the address, so the whole text is on your clipboard too: paste it into the box that says so."; } } catch (COMException) { Say("Another program holds the clipboard. Try again.", false); return; }
        try { if (log.IsChecked == true) { string f = facts.SaveLog(x.Report); more += " The log is on your Desktop: " + Path.GetFileName(f) + ". Attaching it makes it public."; log.IsChecked = false; } } catch (IOException) { more += " The log couldn't be saved."; } catch (UnauthorizedAccessException) { more += " The log couldn't be saved."; }
        try { if (github) open(x.Address); } catch (System.ComponentModel.Win32Exception) { Say("Windows couldn't open your browser. Press Just copy the text instead.", false); return; }
        asked = facts.Of(i).Where(m => x.Report.Contains(Facts.Line(m))).ToList(); posted.Visibility = Visibility.Visible;
        Say((github ? "GitHub opens in your browser. If it asks you to sign in, do that first; if the page is empty after that, come back here and press the button again. Look at it once more there" + (x.Address.Contains("&kind=") ? "" : ", choose the kind at the top") + (i ? "" : ", tick the boxes at its end") + ", then press the green button under it all." : "The text is copied. Paste it where you want to post it.") + more + " Did you post it?", true);
    }
    void Posted() {
        posted.Visibility = Visibility.Collapsed; bool ok = asked.Count == 0 || Receipt.Write(at.Mods, asked.Select(m => m.Stamp));
        Say("Thank you!" + (asked.Count == 0 ? "" : ok ? " In the game, My Reports shows it as sent." : " The note for My Reports in the game couldn't be written, but that changes nothing."), true); words.Text = ""; foreach (Mark m in asked) facts.Marks.Remove(m); string s = said.Text; bug.IsChecked = true; report.Text = facts.Text(false).Replace("\n", "\r\n"); Say(s, true); asked = new List<Mark>();
    }
}
}

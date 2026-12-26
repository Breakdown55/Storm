// Storm desktop | GPL-3.0 | Windows .NET Framework 4.8, no installer.
using System;
using System.IO;
using System.Diagnostics;
using System.Linq;
using System.Collections.Generic;
using System.Globalization;
using System.Drawing;
using System.Drawing.Drawing2D;
using System.Drawing.Text;
using System.Windows.Forms;
using System.Text.RegularExpressions;
using System.Threading.Tasks;

[assembly: System.Reflection.AssemblyTitle("Storm")]
[assembly: System.Reflection.AssemblyProduct("Storm")]

static class Brand
{
    public const string Name = "Storm";
}

sealed class Hub : IDisposable
{
    readonly Process proc;
    readonly bool home;
    public int Pieces { get; private set; }

    static int InstalledPieces(string dir)
    {
        if (!Directory.Exists(Path.Combine(dir, "data", "bb", "6")))
            return 0;
        string location = Path.Combine(dir, "data", "wld-path.txt");
        string root = File.Exists(location) ? Path.Combine(dir, File.ReadLines(location).First())
                                            : Path.Combine(dir, "data", "wld");
        if (Directory.Exists(root) && Directory.GetFiles(root, "db7-*").Length == 76)
        {
            if (Directory.GetFiles(root, "db8-*").Length == 78)
                return 8;
            return 7;
        }
        return 6;
    }

    public Hub(string exe)
    {
        home = exe.StartsWith(Brand.Name, StringComparison.Ordinal);
        string dir = AppDomain.CurrentDomain.BaseDirectory;
        Pieces = Directory.Exists(Path.Combine(dir, "data", "bb", "6")) ? 6 : 0;
        if (exe == Brand.Name)
            Pieces = InstalledPieces(dir);
        proc = Process.Start(new ProcessStartInfo(Path.Combine(dir, exe + ".exe"), "hub") {
            WorkingDirectory = dir, UseShellExecute = false, RedirectStandardInput = true,
            RedirectStandardOutput = true, CreateNoWindow = true
        });
    }

    public void Write(string s)
    {
        lock (proc)
        {
            proc.StandardInput.WriteLine(s);
            proc.StandardInput.Flush();
        }
    }

    public static string Field(string s, string key)
    {
        return Regex.Match(s, @"(?:^|\s)" + key + "=(\"[^\"]*\"|\\S+)").Groups[1].Value.Trim('"');
    }

    public string Read(string type, Action<string> info = null)
    {
        for (;;)
        {
            string s = proc.StandardOutput.ReadLine();
            if (s == null)
                throw new Exception(
                    "The engine has stopped. Check the data folder and restart Play.");
            if (s.StartsWith("error "))
                throw new Exception(Field(s, "message"));
            if (s.StartsWith("info ") && info != null)
                info(s);
            if (s == type || s.StartsWith(type + " "))
                return s;
        }
    }

    public void Init(int threads = 6, int cache = 24, int neural = -1, bool match = false,
                     bool tactical = false)
    {
        Write("hub");
        string id = Read("id");
        if (home && Field(id, "name") != Brand.Name)
            throw new Exception("Unexpected engine identity.");
        Read("wait");
        if (neural >= 0)
            Write("set-param name=neural value=" + neural);
        if (match)
        {
            Write("set-param name=tactical value=" + (tactical ? "true" : "false"));
            Write("set-param name=challenges value=false");
        }
        Write("set-param name=threads value=" + threads);
        Write("set-param name=bb-size value=" + Pieces);
        if (Pieces > 6)
            Write("set-param name=egdb-cache value=256");
        Write("set-param name=tt-size value=" + cache);
        Write("set-param name=book-margin value=0");
        Write("init");
        Read("ready");
    }

    public string State(string setup)
    {
        Write(setup);
        Write("state");
        try
        {
            return Read("state");
        }
        catch
        {
            if (!proc.HasExited)
                Read("state");
            throw;
        }
    }

    public string Search(string setup, string seconds, bool analyze, Action<string> progress)
    {
        Write(setup);
        Write("level move-time=" + seconds);
        Write(analyze ? "go analyze" : "go think");
        return Field(Read("done", progress), "move");
    }

    public void Dispose()
    {
        try
        {
            if (!proc.HasExited)
            {
                Write("stop");
                Write("quit");
                if (!proc.WaitForExit(500))
                    proc.Kill();
            }
        }
        catch
        {
        }
        proc.Dispose();
    }
}

sealed class Board : Form
{
    const int W = 1112, H = 822, BX = 40, BY = 130, S = 64, RX = 718;
    const string Start = "Wbbbbbbbbbbbbbbbbbbbbeeeeeeeeeewwwwwwwwwwwwwwwwwwww";
    static readonly Color Bg = C(0x101c1d), Panel = C(0x1a2b2c), Raised = C(0x263b3b),
                          Line = C(0x344948), TextColor = C(0xf5f4e9), Muted = C(0xa3b9b6),
                          Lime = C(0xc5f17d), Dark = C(0x112120);
    readonly string[] Modes =
        File.Exists(Path.Combine(AppDomain.CurrentDomain.BaseDirectory, "scan31.exe"))
            ? new[] { "Play as White", "Play as Black", "Analysis board", Brand.Name + " vs Scan",
                      "Scan vs " + Brand.Name }
            : new[] { "Play as White", "Play as Black", "Analysis board" };
    readonly string[] Times = { "0.08", "0.10", "0.16", "0.25", "0.50", "1",
                                "2",    "3",    "5",    "10",   "30" };
    List<string> history = new List<string>(), paths = new List<string>();
    int ply = 0, selected = 0, mode = 0, clockIndex = 5, study = 3, threads = 6, cache = 24,
        neural = 30;
    int edition = TableEdition;
    public const int TableEdition = 10;
    string VersionLabel
    {
        get {
            return (edition / 10) + "." + (edition % 10);
        }
    }
    string EvalLabel
    {
        get {
            return neural == 0 ? "Pattern" : neural == 100 ? "Neural" : "Hybrid " + neural + "%";
        }
    }
    string ThreadLabel
    {
        get {
            return threads + (threads == 1 ? " thread" : " threads");
        }
    }
    string CacheLabel
    {
        get {
            return cache == 26 ? "1 GiB" : (1 << (cache - 16)) + " MiB";
        }
    }
    string position = Start, fen = "", setup = "pos start", status = "playing",
           message = "Loading endgame tables…";
    string[] legal = {}, routes = {};
    string preview = "", info = "", lastEngine = "", scoreSide = "", wdl = "";
    bool busy = true, thinking = false, watch = false, flipped = false, coords = true,
         closing = false, cancel = false;
    Hub engine, scan, active, loading;
    float scale = 1, left, top;
    Graphics g;
    readonly Dictionary<string, RectangleF> hits = new Dictionary<string, RectangleF>();
    string hover = "";

    static Color C(int n)
    {
        return Color.FromArgb(255, n >> 16, (n >> 8) & 255, n & 255);
    }

    static string[] Words(string s)
    {
        return s.Split(new[] { ' ' }, StringSplitOptions.RemoveEmptyEntries);
    }

    static int From(string s)
    {
        return int.Parse(s.Split('-', 'x')[0]);
    }

    static int To(string s)
    {
        return int.Parse(s.Split('-', 'x')[1]);
    }

    static string Short(string m)
    {
        return m == "" ? "" : From(m) + (m.Contains("x") ? "×" : "–") + To(m);
    }

    static string Label(string p)
    {
        return p.Replace("x", "×").Replace("-", "–");
    }

    string Side
    {
        get {
            return position[0] == 'W' ? "White" : "Black";
        }
    }
    bool Human
    {
        get {
            return mode == 2 || (mode == 0 && Side == "White") || (mode == 1 && Side == "Black");
        }
    }
    bool ScanTurn
    {
        get {
            return (mode == 3 && Side == "Black") || (mode == 4 && Side == "White");
        }
    }
    string Cmd
    {
        get {
            return setup + " moves=\"" + string.Join(" ", history.Take(ply)) + "\"";
        }
    }
    bool BlackStart
    {
        get {
            return setup.StartsWith("pos fen=B");
        }
    }
    bool Playing
    {
        get {
            return status == "playing";
        }
    }
    string Title
    {
        get {
            if (!Playing)
                return status == "white"   ? "White wins"
                       : status == "black" ? "Black wins"
                                           : "Game drawn";
            if (thinking)
                return lastEngine + " is thinking";
            if (busy && fen == "")
                return "Preparing board";
            return Side + " to move";
        }
    }

    public Board()
    {
        Text = Brand.Name + "   •   International draughts";
        edition = TableEdition;
        threads = 1;
        cache = 22;
        study = 0;
        neural = 0;
        Text = Brand.Name + " " + VersionLabel + "   •   International draughts";
        BackColor = Bg;
        DoubleBuffered = true;
        AutoScaleMode = AutoScaleMode.None;
        ResizeRedraw = true;
        var area = Screen.PrimaryScreen.WorkingArea;
        float f = Math.Min(1.12f, Math.Min((area.Height - 65f) / H, (area.Width - 50f) / W));
        ClientSize = new Size((int)(W * f), (int)(H * f));
        MinimumSize = new Size(740, 570);
        StartPosition = FormStartPosition.CenterScreen;
        KeyPreview = true;
        FormClosing += (s, e) =>
        {
            closing = true;
            if (engine != null)
                engine.Dispose();
            if (scan != null)
                scan.Dispose();
            if (loading != null)
                loading.Dispose();
        };
        Shown += async (s, e) =>
        {
            try
            {
                await StartSession();
            }
            catch (Exception ex)
            {
                Fail(ex);
            }
        };
    }

    async Task StartSession()
    {
        engine = new Hub(Brand.Name);
        await Task.Run(() => engine.Init(threads, cache, neural, true, false));
        if (closing)
            return;
        SetStudy(study);
        await RefreshBoard();
        busy = false;
        Invalidate();
    }

    void CheckStart(string path)
    {
        try
        {
            var ready = StartSession();
            while (!ready.IsCompleted)
            {
                Application.DoEvents();
                System.Threading.Thread.Sleep(5);
            }
            ready.GetAwaiter().GetResult();
            if (edition != TableEdition || threads != 1 || cache != 22 || study != 0 ||
                neural != 0 || !Text.Contains(VersionLabel) || Times[clockIndex] != "1" ||
                position != Start || !Human || busy || !legal.Contains("34-30"))
                throw new Exception("Incorrect startup settings.");
            if (!Text.StartsWith("Storm ") || !GameText().Contains("[Black \"Storm\"]"))
                throw new Exception("Incorrect desktop or PDN name.");
            using (var bmp = new Bitmap(W, H)) using (var ctx = Graphics.FromImage(bmp))
            {
                Draw(ctx, W, H);
                bmp.Save(path + "-start.png");
            }
            string cmd = "pos start moves=\"34-30\"";
            var replies = Words(Hub.Field(engine.State(cmd), "legal"));
            if (!replies.Contains(engine.Search(cmd, "1", false, null)))
                throw new Exception("Bad first reply.");
        }
        finally
        {
            if (engine != null)
                engine.Dispose();
        }
    }

    void Fail(Exception ex)
    {
        if (closing)
            return;
        busy = thinking = watch = false;
        message = "";
        Invalidate();
        MessageBox.Show(this, ex.Message, Brand.Name, MessageBoxButtons.OK,
                        MessageBoxIcon.Information);
    }

    void Sync(string state)
    {
        position = Hub.Field(state, "pos");
        fen = Hub.Field(state, "fen");
        status = Hub.Field(state, "status");
        wdl = Hub.Field(state, "wdl");
        legal = Words(Hub.Field(state, "legal"));
        routes = Words(Hub.Field(state, "paths"));
        selected = 0;
        preview = "";
        message = "";
        Invalidate();
    }

    async Task RefreshBoard()
    {
        string cmd = Cmd;
        string s = await Task.Run(() => engine.State(cmd));
        Sync(s);
    }

    void EraseStats()
    {
        preview = "";
        info = "";
        lastEngine = "";
        scoreSide = "";
    }

    void Save(string m)
    {
        int i = Array.IndexOf(legal, m);
        if (i < 0)
            throw new Exception("Engine returned a move outside the legal list.");
        if (ply < history.Count)
        {
            history.RemoveRange(ply, history.Count - ply);
            paths.RemoveRange(ply, paths.Count - ply);
        }
        history.Add(m);
        paths.Add(routes[i]);
        ply++;
    }

    void SetStudy(int index)
    {
        study = index;
        engine.Write("set-param name=study value=" + index);
        EraseStats();
        message = study == 0 ? "Opening studies will rotate" : "Using opening study " + study;
        Invalidate();
    }

    void SetThreads(int count)
    {
        threads = count;
        engine.Write("set-param name=threads value=" + count);
        if (scan != null)
            scan.Write("set-param name=threads value=" + count);
        EraseStats();
        message = ThreadLabel + " per engine";
        Invalidate();
    }

    async Task Configure(int nextThreads, int nextCache, int nextNeural, int nextEdition,
                         bool matchMode = false)
    {
        // Cache size is fixed at Hub initialization. Keep the board,
        // and existing engine intact until its replacement is ready.
        if (cache != nextCache || neural != nextNeural || edition != nextEdition)
        {
            message = "Loading engine settings…";
            Invalidate();
            if (scan != null)
            {
                scan.Dispose();
                scan = null;
            }
            var next = new Hub(Brand.Name);
            loading = next;
            string cmd = Cmd;
            try
            {
                var state = await Task.Run(() =>
                                           {
                                               next.Init(nextThreads, nextCache, nextNeural,
                                                         matchMode, false);
                                               return next.State(cmd);
                                           });
                if (closing)
                    return;
                if (Hub.Field(state, "pos") != position)
                    throw new Exception("Position mismatch while changing settings.");
                engine.Dispose();
                engine = next;
                cache = nextCache;
                neural = nextNeural;
                edition = nextEdition;
                Text = Brand.Name + " " + VersionLabel + "   •   International draughts";
            }
            finally
            {
                if (!closing && engine != next)
                    next.Dispose();
                loading = null;
            }
        }
    }

    async Task SetEvaluation(int nextNeural)
    {
        await Configure(threads, cache, nextNeural, TableEdition, true);
        if (closing)
            return;
        SetStudy(study);
        message = Brand.Name + " " + VersionLabel + "   ·   " + EvalLabel;
        Invalidate();
    }

    async Task Go(bool hint, bool practical = false)
    {
        if (!Playing || closing)
            return;
        bool useScan = !hint && ScanTurn;
        lastEngine = useScan ? "Scan 3.1" : Brand.Name;
        scoreSide = Side;
        info = "";
        thinking = true;
        cancel = false;
        preview = "";
        selected = 0;
        string seconds = Times[clockIndex], cmd = Cmd;
        Invalidate();
        if (useScan && scan == null)
        {
            message = "Loading Scan 3.1…";
            Invalidate();
            scan = new Hub("scan31");
            await Task.Run(() => scan.Init(threads, cache));
        }
        if (closing)
            return;
        message = "";
        if (cancel)
        {
            thinking = false;
            watch = false;
            return;
        }
        active = useScan ? scan : engine;
        var updates = new Progress<string>(s =>
                                           {
                                               if (!closing && thinking)
                                               {
                                                   info = s;
                                                   Invalidate();
                                               }
                                           });
        string final = "";
        string move = await Task.Run(() => active.Search(cmd, seconds, hint && !practical,
                                                         s =>
                                                         {
                                                             final = s;
                                                             ((IProgress<string>)updates).Report(s);
                                                         }));
        thinking = false;
        active = null;
        if (closing)
            return;
        info = final;
        if (cancel)
        {
            watch = false;
            message = "Search stopped";
            Invalidate();
            return;
        }
        if (hint)
            preview = move;
        else
        {
            Save(move);
            await RefreshBoard();
        }
        Invalidate();
    }

    async Task Auto()
    {
        if (mode < 2 && !Human && Playing)
            await Go(false);
        while (watch && mode >= 3 && Playing && !closing)
        {
            await Go(false);
            if (!watch || !Playing || closing)
                break;
            await Task.Delay(360);
        }
        watch = false;
    }

    async Task PlayTurn(string m)
    {
        if (m == "")
            return;
        EraseStats();
        Save(m);
        await RefreshBoard();
        await Auto();
    }

    void ShowChoices(string[] choices, Action<int> action)
    {
        var menu =
            new ContextMenuStrip() { ShowImageMargin = false, Font = new Font("Segoe UI", 11) };
        for (int i = 0; i < choices.Length; i++)
        {
            int n = i;
            menu.Items.Add(choices[n], null, (s, e) => action(n));
        }
        menu.Closed += (s, e) => BeginInvoke((Action)(() => menu.Dispose()));
        menu.Show(Cursor.Position);
    }

    async Task PickSquare(int square)
    {
        if (!Human || !Playing || !legal.Any() || square == 0)
            return;
        int[] match = Enumerable.Range(0, legal.Length)
                          .Where(i => From(legal[i]) == selected && To(legal[i]) == square)
                          .ToArray();
        if (match.Length == 1)
            await PlayTurn(legal[match[0]]);
        else if (match.Length > 1)
            ShowChoices(match.Select(i => Label(routes[i])).ToArray(), i => Act("move" + match[i]));
        else
            selected = selected != square && legal.Any(m => From(m) == square) ? square : 0;
    }

    async Task Reset(int setting, string from = "pos start")
    {
        string data = await Task.Run(() => engine.State(from));
        mode = setting;
        setup = from;
        history.Clear();
        paths.Clear();
        ply = 0;
        flipped = mode == 1;
        EraseStats();
        Sync(data);
        engine.Write("new-game");
        if (scan != null)
            scan.Write("new-game");
        await Auto();
    }

    void Copy(string s, string confirmation)
    {
        Clipboard.SetText(s);
        message = confirmation;
    }

    string GameText()
    {
        string result = Playing             ? "*"
                        : status == "white" ? "2-0"
                        : status == "black" ? "0-2"
                                            : "1-1";
        string text = "[GameType \"20\"]\r\n[Result \"" + result + "\"]\r\n";
        if (mode >= 3)
        {
            bool first = mode == 3;
            text += "[White \"" + (first ? Brand.Name : "Scan 3.1") + "\"]\r\n[Black \"" +
                    (first ? "Scan 3.1" : Brand.Name) + "\"]\r\n";
        }
        else if (mode < 2)
        {
            text += "[White \"" + (mode == 0 ? "Player" : Brand.Name) + "\"]\r\n[Black \"" +
                    (mode == 0 ? Brand.Name : "Player") + "\"]\r\n";
        }
        if (setup != "pos start")
            text += "[SetUp \"1\"]\r\n[FEN \"" + setup.Substring(8) + "\"]\r\n";
        text += "\r\n";
        for (int i = 0; i < ply; i++)
        {
            int n = i + (BlackStart ? 1 : 0);
            if (n % 2 == 0)
                text += (n / 2 + 1) + ". ";
            else if (i == 0)
                text += "1... ";
            text += paths[i] + " ";
        }
        return text + result;
    }

    string LoadFen()
    {
        using (var box = new Form() { Text = "Load a position",
                                      StartPosition = FormStartPosition.CenterParent,
                                      ClientSize = new Size(480, 144),
                                      FormBorderStyle = FormBorderStyle.FixedDialog,
                                      MaximizeBox = false, MinimizeBox = false })
        {
            var field = new TextBox() { Left = 17, Top = 48, Width = 446, Text = fen,
                                        Font = new Font("Consolas", 11) };
            var ok = new Button() { Left = 353,  Top = 93,      Width = 110,
                                    Height = 32, Text = "Load", DialogResult = DialogResult.OK };
            box.Controls.AddRange(new Control[] {
                field, ok,
                new Label() { Left = 16, Top = 16, Width = 440,
                              Text = "International FEN     •     Example   W:W32:B17,27,28",
                              Font = new Font("Segoe UI", 10) }
            });
            box.AcceptButton = ok;
            return box.ShowDialog(this) == DialogResult.OK
                       ? field.Text.Trim().TrimEnd('.').ToUpperInvariant()
                       : "";
        }
    }

    async void Act(string id)
    {
        if (id == "flip")
        {
            flipped = !flipped;
            Invalidate();
            return;
        }
        if (id == "coords")
        {
            coords = !coords;
            Invalidate();
            return;
        }
        if (id == "pause" || (id == "main" && thinking))
        {
            cancel = true;
            watch = false;
            if (active != null)
                try
                {
                    active.Write("stop");
                }
                catch
                {
                }
            return;
        }
        if (busy || id == "")
            return;
        busy = true;
        message = "";
        try
        {
            if (id == "main")
            {
                if (!Playing)
                    await Reset(mode);
                else if (mode >= 3)
                {
                    watch = true;
                    await Auto();
                }
                else
                    await Go(Human);
            }
            else if (id == "commit")
                await PlayTurn(preview);
            else if (id == "mode")
                ShowChoices(Modes, i => Act("set" + i));
            else if (id == "new")
                await Reset(mode);
            else if (id == "speed")
                ShowChoices(Times.Select(t => t + " s per move").ToArray(), i =>
                                                                            {
                                                                                clockIndex = i;
                                                                                Invalidate();
                                                                            });
            else if (id == "options")
                ShowChoices(new[] { "Suggest match move", "Evaluation…", "Opening study…",
                                    "Search threads…", "Load FEN…", "Copy FEN", "Copy PDN",
                                    "Show / hide numbers" },
                            i => Act(new[] {
                                "hint", "evaluation", "study", "threads", "load", "fen", "pdn",
                                    "coords"
                            }[i]));
            else if (id == "evaluation")
            {
                int[] values = { 0, 30, 50, 100 };
                string[] labels = { "Storm patterns (default)", "30% neural", "50% neural",
                                    "100% neural" };
                for (int i = 0; i < values.Length; i++)
                    if (values[i] == neural)
                        labels[i] += "   ✓";
                ShowChoices(labels, i => Act("weight" + values[i]));
            }
            else if (id.StartsWith("weight"))
                await SetEvaluation(int.Parse(id.Substring(6)));
            else if (id == "threads")
            {
                int[] options = { 1, 2, 3, 4, 6, 8, 10, 12, 16 };
                ShowChoices(options
                                .Select(n => n + (n == 1 ? " thread" : " threads") +
                                             (n == threads ? "     ✓" : ""))
                                .ToArray(),
                            i => Act("workers" + options[i]));
            }
            else if (id.StartsWith("workers"))
                SetThreads(int.Parse(id.Substring(7)));
            else if (id == "hint")
            {
                if (!Human || !Playing)
                    message = "Choose a playable turn to get a hint";
                else
                    await Go(true, true);
            }
            else if (id == "study")
            {
                var names = new[] { "Rotate by pair",
                                    "1    32–27     /     18–22",
                                    "2    34–29     /     19–23",
                                    "3    32–28     /     19–23",
                                    "4    32–28     /     18–22",
                                    "5    33–29     /     18–22",
                                    "6    31–27     /     19–23",
                                    "7    34–30     /     19–23",
                                    "8    32–27     /     18–22",
                                    "9    32–28     /     18–22    ·   Extended" };
                names[study] += "     ✓";
                ShowChoices(names, i => Act("opening" + i));
            }
            else if (id.StartsWith("opening"))
                SetStudy(int.Parse(id.Substring(7)));
            else if (id == "load")
            {
                string input = LoadFen();
                if (input != "")
                {
                    if (!Regex.IsMatch(input,
                                       @"^[WB]:(W[K0-9,\-]*:B[K0-9,\-]*|B[K0-9,\-]*:W[K0-9,\-]*)$"))
                        throw new Exception("Use an international FEN such as W:W32:B17,27,28.");
                    await Reset(2, "pos fen=" + input);
                }
            }
            else if (id == "fen")
                Copy(fen, "FEN copied");
            else if (id == "pdn")
                Copy(GameText(), "PDN copied");
            else if (id == "undo")
            {
                int n = mode < 2 && Human && ply >= 2 ? 2 : 1;
                ply = Math.Max(0, ply - n);
                EraseStats();
                await RefreshBoard();
            }
            else if (id.StartsWith("set"))
                await Reset(int.Parse(id.Substring(3)));
            else if (id.StartsWith("sq"))
                await PickSquare(int.Parse(id.Substring(2)));
            else if (id.StartsWith("move"))
                await PlayTurn(legal[int.Parse(id.Substring(4))]);
            else if (id.StartsWith("to") || id.StartsWith("at"))
            {
                ply = Math.Max(0, Math.Min(history.Count, int.Parse(id.Substring(2))));
                EraseStats();
                await RefreshBoard();
            }
        }
        catch (Exception ex)
        {
            Fail(ex);
        }
        finally
        {
            if (!closing)
            {
                busy = false;
                thinking = false;
                Invalidate();
            }
        }
    }

    // All geometry is specified in board units and scales together with the window.
    static GraphicsPath Round(float x, float y, float w, float h, float radius)
    {
        var p = new GraphicsPath();
        float d = 2 * radius;
        p.AddArc(x, y, d, d, 180, 90);
        p.AddArc(x + w - d, y, d, d, 270, 90);
        p.AddArc(x + w - d, y + h - d, d, d, 0, 90);
        p.AddArc(x, y + h - d, d, d, 90, 90);
        p.CloseFigure();
        return p;
    }

    void Box(Color colour, float x, float y, float w, float h, float radius = 0)
    {
        using (var b = new SolidBrush(colour))
        {
            if (radius == 0)
                g.FillRectangle(b, x, y, w, h);
            else
                using (var p = Round(x, y, w, h, radius)) g.FillPath(b, p);
        }
    }

    void Stroke(Color colour, float x, float y, float w, float h, float radius = 0, float width = 1)
    {
        using (var pen = new Pen(colour, width))
        {
            if (radius == 0)
                g.DrawRectangle(pen, x, y, w, h);
            else
                using (var p = Round(x, y, w, h, radius)) g.DrawPath(pen, p);
        }
    }

    void Circle(Color c, float x, float y, float r)
    {
        using (var b = new SolidBrush(c)) g.FillEllipse(b, x - r, y - r, 2 * r, 2 * r);
    }

    void Ring(Color c, float x, float y, float r, float w)
    {
        using (var pen = new Pen(c, w)) g.DrawEllipse(pen, x - r, y - r, 2 * r, 2 * r);
    }

    void T(string s, float x, float y, float w, float h, float size, Color colour,
           bool bold = false, int align = 0, string family = "Segoe UI")
    {
        using (
            var font = new Font(
                family, size, bold ? FontStyle.Bold : FontStyle.Regular,
                GraphicsUnit.Pixel)) using (var brush =
                                                new SolidBrush(
                                                    colour)) using (var fmt = new StringFormat() {
            LineAlignment = StringAlignment.Center, Alignment = (StringAlignment)align,
            FormatFlags = StringFormatFlags.NoWrap, Trimming = StringTrimming.EllipsisCharacter
        })
        {
            g.DrawString(s, font, brush, new RectangleF(x, y, w, h), fmt);
        }
    }

    void Hit(string id, float x, float y, float w, float h)
    {
        hits[id] = new RectangleF(x, y, w, h);
    }

    void Btn(string id, string label, int x, int y, int w, int h, bool primary = false,
             bool enabled = true)
    {
        bool over = hover == id && enabled;
        Color bg = primary ? (over ? C(0xd6ffa0) : Lime) : (over ? C(0x355050) : Raised);
        if (enabled)
            Hit(id, x, y, w, h);
        Box(enabled ? bg : Panel, x, y, w, h, 9);
        T(label, x, y - 1, w, h, primary ? 16 : 14, enabled ? (primary ? Dark : TextColor) : Muted,
          true, 1);
    }

    void NavIcon(string id, string symbol, int x, int y, bool enabled = true)
    {
        if (enabled)
            Hit(id, x, y, 34, 34);
        if (hover == id && enabled)
            Box(Raised, x, y, 34, 34, 7);
        T(symbol, x, y - 2, 34, 34, 18, enabled ? TextColor : Line, false, 1, "Segoe MDL2 Assets");
    }

    void Choice(string id, string label, int x, int y, int w)
    {
        Hit(id, x, y, w, 42);
        Box(hover == id ? C(0x355050) : Raised, x, y, w, 42, 8);
        T(label, x + 11, y - 1, w - 35, 42, 15, TextColor, true);
        T("\uE70D", x + w - 30, y, 24, 42, 11, Muted, false, 1, "Segoe MDL2 Assets");
    }

    void Piece(float x, float y, float r, bool white, bool king)
    {
        Color low = white ? C(0xb9b5a2) : C(0x080f12);
        Color face = white ? C(0xfffdf1) : C(0x3b494d);
        Color baseC = white ? C(0xe2dfcc) : C(0x131f23);
        Color groove = white ? C(0xb7b39e) : C(0x0d1719);
        Color high = white ? C(0xfffef6) : C(0x536469);
        Circle(Color.FromArgb(65, 0, 0, 0), x + 1, y + r * .14f, r * 1.055f);
        Circle(low, x, y + r * .1f, r);
        Ring(white ? C(0x777e70) : C(0x0c1a1e), x, y + r * .1f, r, 1);
        if (king)
        {
            Ring(C(0xd9b361), x, y + 2, r - 1, 2);
            y -= 3;
        }
        y -= 1;
        using (var br = new LinearGradientBrush(new PointF(x - r * .55f, y - r),
                                                new PointF(x + r * .4f, y + r), face, baseC))
            g.FillEllipse(br, x - r, y - r, r * 2, r * 2);
        Ring(high, x, y - .4f, r - 1, 1.5f);
        if (r < 13)
            return;
        Ring(groove, x, y, r * .78f, 1.5f);
        Ring(high, x, y + 1, r * .73f, 1);
        Ring(groove, x, y - .5f, r * .62f, .9f);
        if (king)
        {
            PointF[] crown = { new PointF(x - 12, y - 7), new PointF(x - 6, y - 2),
                               new PointF(x, y - 10),     new PointF(x + 6, y - 2),
                               new PointF(x + 12, y - 7), new PointF(x + 8, y + 5),
                               new PointF(x - 8, y + 5) };
            Color gold = white ? C(0x946320) : C(0xffda83);
            using (var br = new SolidBrush(gold)) g.FillPolygon(br, crown);
            Box(gold, x - 8, y + 7, 16, 2);
        }
    }

    PointF Center(int sq)
    {
        int r = (sq - 1) / 5, c = ((sq - 1) % 5) * 2 + 1 - r % 2;
        return new PointF(BX + (flipped ? 9 - c : c) * S + S / 2,
                          BY + (flipped ? 9 - r : r) * S + S / 2);
    }

    void DrawBoard()
    {
        Box(C(0x081011), BX - 6, BY - 4, 652, 652, 11);
        Box(C(0x304543), BX - 5, BY - 5, 650, 650, 10);
        var state = g.Save();
        using (var border = Round(BX, BY, 640, 640, 6)) g.SetClip(border);
        g.SmoothingMode = SmoothingMode.None;
        Box(C(0xd8dfc9), BX, BY, 640, 640);
        string last = ply == 0 ? "" : history[ply - 1];
        for (int sq = 1; sq <= 50; sq++)
        {
            var p = Center(sq);
            bool hint = preview != "" && (From(preview) == sq || To(preview) == sq);
            bool played = last != "" && (From(last) == sq || To(last) == sq);
            Color tile = selected == sq || hint ? C(0x99bd64) : played ? C(0x829754) : C(0x597875);
            Box(tile, p.X - 32, p.Y - 32, 64, 64);
            Hit("sq" + sq, p.X - 32, p.Y - 32, 64, 64);
        }
        g.SmoothingMode = SmoothingMode.AntiAlias;
        for (int sq = 1; sq <= 50; sq++)
        {
            var p = Center(sq);
            char v = position[sq];
            if (coords)
                T(sq.ToString(), p.X - 32, p.Y - 32, 21, 14, 10.5f, C(0xeaf2d9), true, 0);
            bool target = selected > 0 && legal.Any(m => From(m) == selected && To(m) == sq);
            if (hover == "sq" + sq && Human && !busy && (legal.Any(m => From(m) == sq) || target))
                Stroke(Lime, p.X - 30, p.Y - 30, 60, 60, 4, 2);
            if (v != 'e')
                Piece(p.X, p.Y + .8f, 25, Char.ToUpperInvariant(v) == 'W', Char.IsUpper(v));
            if (selected == sq || target && v != 'e')
                Ring(Lime, p.X, p.Y, 28, 3);
            if (target && v == 'e')
            {
                Circle(C(0x344e44), p.X, p.Y, 11);
                Circle(Lime, p.X, p.Y, 8);
            }
        }
        if (preview != "")
        {
            int i = Array.IndexOf(legal, preview);
            if (i >= 0)
            {
                var pts = routes[i].Split('-', 'x').Select(a => Center(int.Parse(a))).ToArray();
                using (var pen = new Pen(Color.FromArgb(225, 201, 255, 105), 5))
                {
                    pen.LineJoin = LineJoin.Round;
                    pen.StartCap = LineCap.Round;
                    using (var tip = new AdjustableArrowCap(4.4f, 5, true))
                    {
                        pen.CustomEndCap = tip;
                        g.DrawLines(pen, pts);
                    }
                }
            }
        }
        g.Restore(state);
    }

    void Player(bool white, int y)
    {
        string name = white ? "White" : "Black";
        string role = mode == 2              ? "Analysis"
                      : mode >= 3            ? (white == (mode == 3) ? Brand.Name : "Scan 3.1")
                      : white == (mode == 0) ? "You"
                                             : Brand.Name;
        int count = position.Skip(1).Count(ch => Char.ToUpperInvariant(ch) == (white ? 'W' : 'B'));
        Piece(52, y, 10, white, false);
        T(name, 70, y - 16, 60, 32, 16, TextColor, true);
        T(role, 130, y - 16, 130, 32, 14, Muted);
        if (Side == name && Playing)
            Circle(Lime, QualityX(role), y + 1, 4);
        T(count + (count == 1 ? " piece" : " pieces"), 560, y - 16, 120, 32, 14, Muted, false, 2);
    }

    float QualityX(string role)
    {
        return role == "You" ? 171 : role == Brand.Name ? 233 : role == "Analysis" ? 196 : 198;
    }

    void DrawHistory()
    {
        int x = RX, y = 519;
        Box(Panel, x, y, 354, 280, 15);
        T("Moves", x + 18, y + 8, 189, 35, 18, TextColor, true);
        NavIcon("undo", "\uE7A7", x + 305, y + 9, ply > 0);
        T("Undo", x + 246, y + 9, 60, 34, 13, Muted, false, 2);
        if (ply > 0)
            Hit("undo", x + 249, y + 9, 90, 34);
        Box(Line, x + 19, y + 50, 316, 1);
        if (!history.Any())
        {
            // Small vector timeline icon
            for (int j = 0; j < 3; j++)
            {
                Circle(j == 1 ? Lime : Muted, x + 154, y + 94 + j * 10, 2.7f);
                Box(j == 1 ? Lime : Muted, x + 163, y + 92 + j * 10, 33 - (j == 2 ? 9 : 0), 4, 2);
            }
            T("No moves yet", x, y + 128, 354, 28, 16, TextColor, true, 1);
            T("Select a piece to begin.", x, y + 156, 354, 28, 14, Muted, false, 1);
        }
        else
        {
            int offset = BlackStart ? 1 : 0;
            int total = (history.Count + 1 + offset) / 2;
            int first = Math.Max(0, Math.Min(total - 5, (ply + offset - 1) / 2 - 2));
            for (int j = 0; j < 5 && j + first < total; j++)
            {
                int row = first + j, yy = y + 58 + 32 * j;
                T((row + 1) + ".", x + 14, yy, 43, 30, 14, Muted, false, 1, "Consolas");
                for (int col = 0; col < 2; col++)
                {
                    int index = row * 2 + col - offset;
                    if (index < 0 || index >= history.Count)
                        continue;
                    int xx = x + 60 + col * 137;
                    string id = "at" + (index + 1);
                    Hit(id, xx, yy, 132, 30);
                    bool current = ply == index + 1;
                    if (current || hover == id)
                        Box(current ? C(0x394e39) : Raised, xx, yy, 132, 30, 6);
                    string p =
                        paths[index].Length > 14 ? Short(history[index]) : Label(paths[index]);
                    T(p, xx + 10, yy - 1, 119, 30, 15,
                      current ? Lime : (index >= ply ? Muted : TextColor), current, 0, "Consolas");
                }
            }
        }
        Box(Line, x + 19, y + 223, 316, 1);
        NavIcon("to0", "\uE892", x + 12, y + 234, ply > 0);
        NavIcon("to" + (ply - 1), "\uE76B", x + 63, y + 234, ply > 0);
        T(ply + "  /  " + history.Count, x + 99, y + 233, 156, 36, 14, Muted, true, 1, "Consolas");
        NavIcon("to" + (ply + 1), "\uE76C", x + 257, y + 234, ply < history.Count);
        NavIcon("to" + history.Count, "\uE893", x + 307, y + 234, ply < history.Count);
    }

    void PanelContent()
    {
        int x = RX;
        T("MODE", x + 1, 86, 200, 23, 12, Muted, true);
        T("MOVE TIME", x + 238, 86, 116, 23, 12, Muted, true);
        Choice("mode", Modes[mode], x, 115, 224);
        Choice("speed", Times[clockIndex] + " sec", x + 236, 115, 118);
        Box(Panel, x, 177, 354, 324, 15);
        Circle(Lime, x + 25, 210, 4.5f);
        T(Title, x + 38, 189, 304, 40, 22, TextColor, true);
        string desc = message;
        if (desc == "")
        {
            if (!Playing)
                desc = status == "white" || status == "black" ? "No legal moves left"
                       : status == "repetition"               ? "Threefold repetition"
                       : status == "25-move"                  ? "25 moves by each side"
                                                              : "Endgame move limit";
            else if (thinking)
                desc = "Searching for " + Side.ToLowerInvariant() + "   ·   " + ThreadLabel;
            else if (selected > 0)
                desc = "Choose a highlighted destination.";
            else if (legal.Length > 0 && legal[0].Contains("x"))
            {
                int n = legal[0].Split('x').Length - 2;
                desc = "Capture required   ·   " + n + (n == 1 ? " piece" : " pieces");
            }
            else
                desc = legal.Length + " legal moves" +
                       (wdl == "" ? ""
                                  : "   ·   Table " + (wdl == "0"   ? "draw"
                                                       : wdl == "1" ? "win"
                                                                    : "loss"));
        }
        T(desc, x + 18, 229, 322, 24, 14, Muted);
        string primary = watch       ? "Pause match"
                         : thinking  ? "Stop search"
                         : !Playing  ? "New game"
                         : mode >= 3 ? "Run match"
                         : !Human    ? "Play engine move"
                                     : "Find best move";
        bool play = preview != "" && !thinking;
        Btn(watch ? "pause" : "main", primary, x + 19, 270, play ? 179 : 316, 44, true,
            !busy || thinking || watch);
        if (play)
            Btn("commit", "Play " + Short(preview), x + 206, 270, 129, 44);
        Box(Line, x + 19, 332, 316, 1);
        string header =
            info == "" ? "ENGINE"
                       : (scoreSide.ToUpperInvariant() + "   /   " + lastEngine.ToUpperInvariant());
        T(header, x + 18, 345, 222, 23, 12, Muted, true);
        string source = Hub.Field(info, "source");
        if (source == "" && info != "")
            source = "search";
        string number = Hub.Field(info, "score");
        double score;
        if (source == "repertoire" || source == "experience")
            number = "";
        else if (source == "forced")
            number = "Forced";
        else if (Double.TryParse(number, NumberStyles.Float, CultureInfo.InvariantCulture,
                                 out score))
        {
            if (Math.Abs(score) > 80)
                number = score > 0 ? "Win" : "Loss";
            else if (score > 0)
                number = "+" + number;
        }
        T(number, x + 241, 341, 94, 31, 19, Lime, true, 2, "Consolas");
        if (info == "")
        {
            T(Brand.Name + " " + VersionLabel + "  ·  " + EvalLabel, x + 18, 369, 319, 36, 18,
              TextColor, true);
            T(ThreadLabel + "   ·   " + CacheLabel + "   ·   " +
                  (engine == null ? 6 : engine.Pieces) + "-piece tables",
              x + 18, 407, 315, 26, 15, Muted);
            T("Match play   ·   " + (study == 0 ? "Rotating openings" : "Opening study " + study),
              x + 18, 438, 315, 26, 15, Muted);
        }
        else
        {
            string[] pv = Words(Hub.Field(info, "pv"));
            string best = pv.Length > 0 ? Short(pv[0]) : "…";
            T(best, x + 18, 368, 140, 46, 28, TextColor, true, 0, "Consolas");
            string depth = Hub.Field(info, "depth");
            string d = source == "ballot"       ? "Preset opening"
                       : source == "trial"      ? "Recorded move"
                       : source == "repertoire" ? "Opening study"
                       : source == "experience" ? "Learned opening"
                       : source == "book"       ? "Opening book"
                       : source == "forced"     ? "Only move"
                       : source == "table"      ? "Endgame table"
                       : depth == ""            ? ""
                                                : "Depth " + depth;
            T(d, x + 148, 372, 187, 35, 14, Muted, false, 2);
            T(string.Join("   ", pv.Take(5).Select(Short)), x + 18, 416, 316, 26, 14, TextColor,
              false, 0, "Consolas");
            long nodes;
            if (Int64.TryParse(Hub.Field(info, "nodes"), out nodes) && nodes > 0)
                T(nodes.ToString("N0") + " nodes   ·   " + Hub.Field(info, "time") + " s", x + 18,
                  450, 316, 29, 14, Muted);
        }
        DrawHistory();
    }

    void Draw(Graphics canvas, int width, int height)
    {
        g = canvas;
        hits.Clear();
        scale = Math.Min(width / (float)W, height / (float)H);
        left = (width - W * scale) / 2;
        top = (height - H * scale) / 2;
        g.Clear(Bg);
        g.TranslateTransform(left, top);
        g.ScaleTransform(scale, scale);
        g.SmoothingMode = SmoothingMode.AntiAlias;
        g.TextRenderingHint = TextRenderingHint.AntiAliasGridFit;
        for (int j = 2; j >= 0; j--)
        {
            using (var b = new SolidBrush(j == 0 ? Lime : j == 1 ? C(0x8db96c) : C(0x51795a)))
            {
                g.FillEllipse(b, 40, 22 + 7 * j, 34, 16);
                using (var pen = new Pen(Bg, 2)) g.DrawEllipse(pen, 40, 22 + 7 * j, 34, 16);
            }
        }
        T(Brand.Name, 84, 10, 227, 53, 28, TextColor, true);
        Box(Line, 310, 25, 1, 24);
        T("International draughts", 329, 14, 242, 46, 16, Muted);
        Btn("flip", "Flip board", 718, 17, 104, 39);
        Btn("options", "Game tools", 832, 17, 112, 39);
        Btn("new", "New game", 954, 17, 118, 39);
        Box(Line, 40, 74, 1032, 1);
        Player(flipped, 101);
        DrawBoard();
        Player(!flipped, 796);
        PanelContent();
        g.ResetTransform();
    }

    protected override void OnPaint(PaintEventArgs e)
    {
        Draw(e.Graphics, ClientSize.Width, ClientSize.Height);
    }

    string Target(Point p)
    {
        float x = (p.X - left) / scale, y = (p.Y - top) / scale;
        foreach (var h in hits)
            if (h.Value.Contains(x, y))
                return h.Key;
        return "";
    }

    protected override void OnMouseMove(MouseEventArgs e)
    {
        string next = Target(e.Location);
        if (hover != next)
        {
            hover = next;
            Invalidate();
        }
        Cursor = hover == "" ? Cursors.Default : Cursors.Hand;
    }

    protected override void OnMouseDown(MouseEventArgs e)
    {
        if (e.Button == MouseButtons.Left)
            Act(Target(e.Location));
    }

    protected override bool ProcessCmdKey(ref Message msg, Keys key)
    {
        if (key == Keys.Left)
            Act("to" + (ply - 1));
        else if (key == Keys.Right)
            Act("to" + (ply + 1));
        else if (key == Keys.Home)
            Act("to0");
        else if (key == Keys.End)
            Act("to" + history.Count);
        else if (key == Keys.Space)
            Act(watch ? "pause" : "main");
        else if (key == Keys.Escape)
        {
            if (watch || thinking)
                Act("pause");
            else
            {
                selected = 0;
                preview = "";
                Invalidate();
            }
        }
        else if (key == (Keys.Control | Keys.Z))
            Act("undo");
        else if (key == Keys.F)
            Act("flip");
        else
            return base.ProcessCmdKey(ref msg, key);
        return true;
    }

    [System.Runtime.InteropServices.DllImport("user32.dll")]
    static extern bool SetProcessDPIAware();

    [STAThread]
    public static int Main(string[] args)
    {
        SetProcessDPIAware();
        Application.EnableVisualStyles();
        Application.SetCompatibleTextRenderingDefault(false);
        if (args.Length == 2 && args[0] == "--test-start")
        {
            try
            {
                using (var form = new Board())
                {
                    form.CheckStart(args[1]);
                }
                return 0;
            }
            catch (Exception e)
            {
                File.WriteAllText(args[1] + "-failure.txt", e.ToString());
                return 1;
            }
        }
        Application.Run(new Board());
        return 0;
    }
}

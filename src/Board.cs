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
    const int W = 1330, H = 816, CompactWidth = 1100, BY = 70, S = 72, Extent = 10 * S;
    int BX, RX, sideWidth;
    bool compact;
    const string Start = "Wbbbbbbbbbbbbbbbbbbbbeeeeeeeeeewwwwwwwwwwwwwwwwwwww";
    static readonly Color Bg = C(0xf2f1ef), Panel = Color.White, Raised = C(0xf5f5f4),
                          Line = C(0xe2e1de), TextColor = C(0x373735), Muted = C(0x696966),
                          Blue = C(0x246fba), HoverTint = C(0xd7e9f9), Green = C(0x508622);
    Bitmap wood;
    int held, markStart, scrollRow = -1, visibleRows, resumeMode;
    bool dragging, deselect;
    PointF pointer, pressed;
    RectangleF historyBounds;
    readonly Dictionary<int, Color> marks = new Dictionary<int, Color>();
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

    protected override void Dispose(bool disposing)
    {
        if (disposing && wood != null)
        {
            wood.Dispose();
            wood = null;
        }
        base.Dispose(disposing);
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
        marks.Clear();
        scrollRow = -1;
        CancelGesture();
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
        resumeMode = setting == 2 ? 0 : setting;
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
        if (id == "first")
            id = "to0";
        if (id == "back")
            id = "to" + (ply - 1);
        if (id == "forward")
            id = "to" + (ply + 1);
        if (id == "last")
            id = "to" + history.Count;
        if (id == "flip")
        {
            CancelGesture();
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
            else if (id == "mode" || id == "sideMode")
                ShowChoices(Modes, i => Act("set" + i));
            else if (id == "analysis")
            {
                if (mode != 2)
                {
                    resumeMode = mode;
                    mode = 2;
                }
                else
                    mode = resumeMode;
                selected = 0;
                EraseStats();
            }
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

    void Card(int x, int y, int w, int h)
    {
        Box(Color.FromArgb(10, 35, 27, 16), x - 2, y, w + 4, h + 4, 6);
        Box(Color.FromArgb(16, 35, 27, 16), x - 1, y, w + 2, h + 2, 5);
        Box(Panel, x, y, w, h, 4);
    }

    void DrawIcon(string symbol, int x, int y, int size, Color color)
    {
        if (symbol == "clock")
        {
            Ring(color, x, y, 8, 1.5f);
            using (var pen = new Pen(color, 1.5f))
                g.DrawLines(pen, new[] { new Point(x, y - 5), new Point(x, y), new Point(x + 4, y + 2) });
            return;
        }
        T(symbol, x - 16, y - 16, 32, 32, size, color, false, 1, "Segoe MDL2 Assets");
    }

    void Button(string id, string label, int x, int y, int w, int h, bool primary, bool enabled,
                string symbol = "")
    {
        bool over = enabled && hover == id;
        if (enabled)
            Hit(id, x, y, w, h);
        Color ink = !enabled ? C(0xa4a4a0) : primary ? Color.White : over ? Blue : TextColor;
        Color fill = primary && enabled ? (over ? C(0x185f9f) : Blue) : over ? HoverTint : Raised;
        Box(fill, x, y, w, h, 3);
        if (symbol != "")
        {
            int center = x + w / 2;
            using (var font = new Font("Segoe UI", 15, FontStyle.Bold, GraphicsUnit.Pixel))
                center -= (int)(g.MeasureString(label, font).Width / 2) + 4;
            DrawIcon(symbol, center, y + h / 2, 16, ink);
        }
        T(label, x + (symbol == "" ? 0 : 20), y - 1, w - (symbol == "" ? 0 : 20), h,
          15, ink, true, 1);
    }

    void Choice(string id, string label, string symbol, int x, int y, int w, int h)
    {
        if (!busy)
            Hit(id, x, y, w, h);
        bool over = !busy && hover == id;
        if (over)
            Box(HoverTint, x, y, w, h);
        int indent = symbol == "" ? 10 : 43;
        if (symbol != "")
            DrawIcon(symbol, x + 23, y + h / 2, 18, over ? Blue : Muted);
        T(label, x + indent, y - 1, w - indent - 24, h, 16, over ? Blue : TextColor);
        DrawIcon("\uE70D", x + w - 18, y + h / 2, 12, Muted);
    }

    void Tab(string id, string label, int x, int w, bool current, bool menu)
    {
        if (!busy)
            Hit(id, x, 0, w, 52);
        bool over = hover == id && !busy;
        if (over)
            Box(Color.FromArgb(120, Color.White), x, 0, w, 51);
        if (current)
            Box(Blue, x + 5, 49, w - 10, 3);
        T(label, x, 0, w - (menu ? 14 : 0), 51, 14, current || over ? Blue : TextColor, true, 1);
        if (menu)
            DrawIcon("\uE70D", x + w - 16, 26, 10, Muted);
    }

    void Header(int width)
    {
        // A small bolt forms the Storm mark. Every navigation item works locally.
        Point[] bolt = { new Point(34, 9), new Point(19, 29), new Point(30, 29),
                         new Point(25, 44), new Point(45, 21), new Point(33, 21),
                         new Point(41, 9) };
        using (var brush = new SolidBrush(Blue)) g.FillPolygon(brush, bolt);
        T(Brand.Name, 46, -2, 106, 53, 31, TextColor, false, 0, "Segoe UI Semibold");
        Tab("mode", "PLAY", 165, 84, mode != 2, true);
        Tab("analysis", mode == 2 ? "BACK TO PLAY" : "ANALYSIS", 255, 138, mode == 2, false);
        Tab("options", "TOOLS", 399, 94, false, true);
        int right = width - 20;
        Hit("flip", right - 258, 6, 118, 40);
        Color ink = hover == "flip" ? Blue : TextColor;
        DrawIcon("\uE8AB", right - 241, 26, 17, ink);
        T("Flip board", right - 226, 4, 92, 42, 16, ink);
        Button("new", "New game", right - 132, 7, 132, 37, true, !busy, "\uE710");
    }

    // Create an original maple and walnut surface once per window. A slow wave
    // bends the fine horizontal grain, with a different cut on each square.
    static Bitmap WoodSurface()
    {
        var image = new Bitmap(Extent, Extent, System.Drawing.Imaging.PixelFormat.Format32bppRgb);
        var pixels = new int[Extent * Extent];
        var random = new Random(3742);
        for (int row = 0; row < 10; ++row)
        for (int col = 0; col < 10; ++col)
        {
            bool light = (row + col) % 2 == 0;
            Color tone = light ? C(0xe8c79d) : C(0xba7743);
            var grain = new double[S + 24];
            for (int i = 0; i < grain.Length; i++)
                grain[i] = (random.NextDouble() - .5) * 13;
            double phase = random.NextDouble() * 30;
            double shade = random.NextDouble() * 6 - 3;
            for (int x = 0; x < S; x++)
            {
                double bend = 10 + 1.8 * Math.Sin(x * .044 + phase) + .45 * Math.Sin(x * .11 + phase);
                for (int y = 0; y < S; y++)
                {
                    double v = y + bend;
                    int i = (int)v;
                    double line = grain[i] + (v - i) * (grain[i + 1] - grain[i]);
                    double band = 2.5 * Math.Sin(phase + v * .24) + 1.8 * Math.Sin(phase + v * 1.6);
                    int d = (int)(shade + .72 * line + band + 10 * (random.NextDouble() - .5));
                    pixels[(row * S + y) * Extent + col * S + x] =
                        ((tone.R + d) << 16) | ((tone.G + d) << 8) | (tone.B + d);
                }
            }
        }
        var data = image.LockBits(new Rectangle(0, 0, Extent, Extent),
                                  System.Drawing.Imaging.ImageLockMode.WriteOnly, image.PixelFormat);
        try
        {
            System.Runtime.InteropServices.Marshal.Copy(pixels, 0, data.Scan0, pixels.Length);
        }
        finally
        {
            image.UnlockBits(data);
        }
        return image;
    }

    void Disc(float x, float y, float r, bool white)
    {
        float h = r * .48f, thickness = r * .36f;
        Color edge = white ? C(0x59544e) : C(0x151310);
        using (var side = new LinearGradientBrush(new PointF(x - r - 1, y),
                                                  new PointF(x + r + 1, y), Color.Black, Color.White))
        using (var rim = new Pen(edge, Math.Max(.75f, r / 32)))
        using (var body = new GraphicsPath())
        {
            var stops = new ColorBlend(5);
            stops.Positions = new float[] { 0, .18f, .53f, .82f, 1 };
            stops.Colors = white
                ? new[] { C(0xb3b2af), C(0xdfdedb), Color.White, C(0xf9f9f8), C(0xc6c5c2) }
                : new[] { C(0x171717), C(0x030303), C(0x080808), C(0x444444), C(0x1c1c1c) };
            side.InterpolationColors = stops;
            body.AddArc(x - r, y - h, 2 * r, 2 * h, 180, 180);
            body.AddArc(x - r, y + thickness - h, 2 * r, 2 * h, 0, 180);
            body.CloseFigure();
            g.FillPath(side, body);
            g.DrawPath(rim, body);
            g.FillEllipse(white ? Brushes.White : Brushes.Black, x - r, y - h, 2 * r, 2 * h);
            rim.Color = white ? C(0x605c57) : C(0x77736f);
            g.DrawEllipse(rim, x - r, y - h, 2 * r, 2 * h);
        }
    }

    void Piece(float x, float y, float r, bool white, bool king)
    {
        float face = y - r * .12f;
        using (var shadow = new SolidBrush(Color.FromArgb(45, 39, 19, 6)))
            g.FillEllipse(shadow, x - r, face, r * 2.05f, r * .91f);
        Disc(x, face, r, white);
        if (!king)
            return;
        face -= r * .40f;
        Disc(x, face, r, white);
        using (var pen = new Pen(white ? C(0x87540e) : C(0xffda82), r * .064f))
        {
            float z = r * .44f;
            pen.LineJoin = LineJoin.Round;
            g.DrawPolygon(pen, new PointF[] {
                new PointF(x-z, face-z*.35f), new PointF(x-z*.45f, face+z*.03f),
                new PointF(x, face-z*.53f), new PointF(x+z*.45f, face+z*.03f),
                new PointF(x+z, face-z*.35f), new PointF(x+z*.7f, face+z*.35f),
                new PointF(x-z*.7f, face+z*.35f)
            });
        }
    }

    PointF Center(int sq)
    {
        int r = (sq - 1) / 5, c = ((sq - 1) % 5) * 2 + 1 - r % 2;
        return new PointF(BX + (flipped ? 9 - c : c) * S + S / 2,
                          BY + (flipped ? 9 - r : r) * S + S / 2);
    }

    void Arrow(PointF[] points, Color ink)
    {
        if (points.Length < 2)
            return;
        using (var pen = new Pen(ink, 8))
        using (var tip = new AdjustableArrowCap(4, 4.2f, true))
        {
            pen.LineJoin = LineJoin.Round;
            pen.StartCap = LineCap.Round;
            pen.CustomEndCap = tip;
            g.DrawLines(pen, points);
        }
    }

    void Annotation(int from, int to, Color color)
    {
        PointF a = Center(from), b = Center(to);
        if (from == to)
            Ring(color, a.X, a.Y, S / 2f - 3, 5);
        else
            Arrow(new[] { a, b }, color);
    }

    void DrawBoard()
    {
        for (int i = 6; i > 0; i--)
            Box(Color.FromArgb(8, 55, 36, 17), BX - i, BY - i + 2, Extent + 2 * i, Extent + 2 * i, 4);
        if (wood == null)
            wood = WoodSurface();
        var state = g.Save();
        g.SetClip(new Rectangle(BX, BY, Extent, Extent));
        g.InterpolationMode = InterpolationMode.HighQualityBilinear;
        g.PixelOffsetMode = PixelOffsetMode.Half;
        g.DrawImage(wood, BX, BY, Extent, Extent);
        g.PixelOffsetMode = PixelOffsetMode.Default;
        string last = ply == 0 ? "" : history[ply - 1];
        for (int sq = 1; sq <= 50; sq++)
        {
            var p = Center(sq);
            bool played = last != "" && (From(last) == sq || To(last) == sq);
            bool target = selected > 0 && legal.Any(m => From(m) == selected && To(m) == sq);
            bool over = hover == "sq" + sq && Human && !busy && Playing;
            float x = p.X - S / 2, y = p.Y - S / 2;
            Hit("sq" + sq, x, y, S, S);
            if (played)
                Box(Color.FromArgb(122, 165, 188, 0), x, y, S, S);
            if (selected == sq)
                Box(Color.FromArgb(128, 28, 122, 55), x, y, S, S);
            else if (over && (target || legal.Any(m => From(m) == sq)))
                Box(Color.FromArgb(target ? 105 : 43, 23, 102, 26), x, y, S, S);
            if (target && !over)
                Circle(Color.FromArgb(116, 18, 73, 28), p.X, p.Y, 11);
            char v = position[sq];
            if (v != 'e' && !(dragging && held == sq))
                Piece(p.X, p.Y + 2, S * .445f, Char.ToUpperInvariant(v) == 'W', Char.IsUpper(v));
        }
        if (preview != "")
        {
            int i = Array.IndexOf(legal, preview);
            if (i >= 0)
            {
                var route = routes[i].Split('-', 'x').Select(a => Center(int.Parse(a))).ToArray();
                Arrow(route, Color.FromArgb(188, 20, 116, 31));
            }
        }
        foreach (var mark in marks)
            Annotation(mark.Key / 100, mark.Key % 100, mark.Value);
        int end = SquareAt(pointer);
        if (markStart > 0 && end > 0)
            Annotation(markStart, end, MarkColor());
        if (dragging && held > 0)
        {
            char v = position[held];
            Piece(pointer.X, pointer.Y, S * .46f, Char.ToUpperInvariant(v) == 'W', Char.IsUpper(v));
        }
        g.Restore(state);
        if (coords)
        {
            for (int i = 0; i < 5; i++)
            {
                int row = flipped ? 46 - 10 * i : 5 + 10 * i;
                int col = flipped ? 5 - i : 46 + i;
                T(row.ToString(), BX + Extent + 2, BY + (2 * i + .5f) * S - 11,
                  25, 22, 13, Muted, true);
                T(col.ToString(), BX + (2 * i + .5f) * S - 16, BY + Extent,
                  32, 23, 13, Muted, true, 1);
            }
        }
    }

    void Setting(string id, string name, string value, int y)
    {
        bool edit = id != "" && !busy;
        bool over = edit && hover == id;
        if (edit)
            Hit(id, 18, y, 228, 37);
        if (over)
            Box(HoverTint, 18, y, 228, 37);
        T(name, 33, y, 94, 37, 15, Muted);
        T(value, 123, y, 108, 37, 15, edit ? Blue : TextColor, false, 2);
    }

    void GameInfo()
    {
        Card(18, BY, 228, 172);
        DrawIcon("\uE80A", 50, BY + 40, 27, TextColor);
        T("International", 77, BY + 11, 166, 30, 20, TextColor, true);
        T("10 × 10 draughts", 77, BY + 40, 166, 23, 15, Muted);
        Box(Line, 18, BY + 78, 228, 1);
        Choice("sideMode", Modes[mode], "\uE77B", 18, BY + 80, 228, 45);
        Choice("speed", Times[clockIndex] + " s per move", "clock", 18, BY + 125, 228, 45);

        Card(18, 262, 228, 244);
        T(Brand.Name + " " + VersionLabel, 33, 262, 162, 50, 18, TextColor, true);
        DrawIcon("\uE713", 220, 288, 17, Muted);
        Box(Line, 18, 312, 228, 1);
        Setting("evaluation", "Evaluation", EvalLabel, 315);
        Setting("threads", "Threads", threads.ToString(), 352);
        Setting("", "Hash", CacheLabel, 389);
        Setting("", "Endgames", TableLabel(), 426);
        Setting("study", "Openings", study == 0 ? "Rotate" : "Study " + study, 463);
        if (info != "")
            AnalysisInfo(18, 526, 228);
    }

    string TableLabel()
    {
        return engine == null ? "…" : engine.Pieces == 0 ? "Off" : engine.Pieces + " pieces";
    }

    void AnalysisInfo(int x, int y, int w)
    {
        Card(x, y, w, 150);
        x += 15;
        w -= 30;
        if (info == "")
        {
            T(Brand.Name + " " + VersionLabel, x, y + 3, w, 42, 18, TextColor, true);
            Box(Line, x, y + 46, w, 1);
            T(EvalLabel + "   ·   " + ThreadLabel + "   ·   " + CacheLabel,
              x, y + 54, w, 27, 15, TextColor);
            T("Endgames   ·   " + TableLabel(), x, y + 82, w, 27, 15, Muted);
            T(study == 0 ? "Rotating openings" : "Opening study " + study,
              x, y + 110, w, 27, 15, Muted);
            return;
        }
        string source = Hub.Field(info, "source");
        string number = Hub.Field(info, "score");
        double score;
        if (source == "repertoire" || source == "experience" || source == "forced")
            number = "";
        else if (source == "rule")
            number = "Draw";
        else if (Double.TryParse(number, NumberStyles.Float, CultureInfo.InvariantCulture, out score))
            number = Math.Abs(score) > 80 ? (score > 0 ? "Win" : "Loss")
                     : score > 0 ? "+" + number : number;
        T(lastEngine + "   ·   " + scoreSide, x, y, w - 60, 43, 15, TextColor, true);
        T(number, x + w - 66, y, 66, 43, 19, Blue, true, 2, "Consolas");
        Box(Line, x, y + 44, w, 1);
        string[] pv = Words(Hub.Field(info, "pv"));
        string depth = Hub.Field(info, "depth");
        string detail = source == "ballot"       ? "Preset opening"
                        : source == "trial"      ? "Recorded move"
                        : source == "repertoire" ? "Opening study"
                        : source == "experience" ? "Learned opening"
                        : source == "book"       ? "Opening book"
                        : source == "forced"     ? "Only move"
                        : source == "table"      ? "Endgame table"
                        : source == "rule"       ? "Draw by rule"
                        : depth != ""            ? "Depth " + depth : "Search";
        T(pv.Length > 0 ? Short(pv[0]) : "…", x, y + 47, 71, 38, 21, TextColor, true, 0, "Consolas");
        T(detail, x + 72, y + 47, w - 72, 38, 14, Muted, false, 2);
        T(string.Join("  ", pv.Skip(1).Take(compact ? 4 : 3).Select(Short)),
          x, y + 85, w, 25, 15, TextColor, false, 0, "Consolas");
        long nodes;
        if (Int64.TryParse(Hub.Field(info, "nodes"), out nodes) && nodes > 0)
            T(nodes.ToString("N0") + " nodes  ·  " + Hub.Field(info, "time") + " s",
              x, y + 112, w, 26, 14, Muted);
    }

    void Player(bool white, int y)
    {
        string color = white ? "White" : "Black";
        string player = mode == 2 ? color
                        : mode < 2 ? (white == (mode == 0) ? "You" : Brand.Name)
                        : white == (mode == 3) ? Brand.Name : "Scan 3.1";
        int count = position.Skip(1).Count(c => Char.ToUpperInvariant(c) == color[0]);
        bool turn = Playing && Side == color;
        Card(RX, y, sideWidth, 55);
        Disc(RX + 30, y + 24, 17, white);
        T(player, RX + 60, y - 1, sideWidth - 155, 55, 19, TextColor, true);
        T(count + (count == 1 ? " piece" : " pieces"), RX + sideWidth - 119, y, 85, 55,
          15, Muted, false, 2);
        if (turn)
            Circle(Green, RX + sideWidth - 18, y + 28, 5);
    }

    void NavIcon(string id, string symbol, int x, int y, bool enabled)
    {
        enabled &= !busy;
        if (enabled)
            Hit(id, x, y, 44, 44);
        if (enabled && hover == id)
            Box(HoverTint, x, y, 44, 44, 2);
        DrawIcon(symbol, x + 22, y + 22, 18, enabled ? TextColor : C(0xaaa9a6));
    }

    int RowCount()
    {
        if (history.Count == 0)
            return 0;
        return (history.Count + (BlackStart ? 2 : 1)) / 2;
    }

    void DrawHistory(int y, int h)
    {
        int x = RX, w = sideWidth;
        Card(x, y, w, h);
        T("Moves", x + 15, y, 94, 45, 17, TextColor, true);
        Button("undo", "Undo", x + w - 163, y + 6, 70, 33, false, !busy && ply > 0);
        Button("pdn", "Copy PDN", x + w - 89, y + 6, 83, 33, false, !busy && ply > 0);
        Box(Line, x, y + 45, w, 1);
        historyBounds = new RectangleF(x, y + 46, w, h - 93);
        const int rowHeight = 32;
        visibleRows = (int)historyBounds.Height / rowHeight;
        int offset = BlackStart ? 1 : 0;
        int first = scrollRow >= 0 ? scrollRow : (ply + offset - 1) / 2 - visibleRows / 2;
        first = Math.Max(0, Math.Min(RowCount() - visibleRows, first));
        scrollRow = first;
        if (history.Count == 0)
        {
            int mid = y + h / 2;
            int cx = x + w / 2;
            Ring(Muted, cx - 10, mid - 17, 5, 2);
            using (var pen = new Pen(Muted, 2))
            {
                pen.EndCap = LineCap.ArrowAnchor;
                g.DrawLine(pen, cx - 5, mid - 22, cx + 12, mid - 39);
            }
            T("No moves yet", x, mid - 4, w, 26, 17, TextColor, true, 1);
            string help = !Playing ? Title : Human ? "Select a piece to begin." : "Waiting for " + Side + ".";
            T(help, x, mid + 22, w, 25, 15, Muted, false, 1);
        }
        for (int j = 0; j < visibleRows && first + j < RowCount(); j++)
        {
            int row = first + j, yy = y + 46 + j * rowHeight;
            if (row % 2 == 0)
                Box(Raised, x, yy, w, rowHeight);
            T((row + 1) + ".", x, yy, 46, rowHeight, 14, Muted, false, 1);
            for (int col = 0; col < 2; col++)
            {
                int index = row * 2 + col - offset;
                if (index < 0 || index >= history.Count)
                    continue;
                int cellWidth = (w - 48) / 2, xx = x + 46 + col * cellWidth;
                string id = "at" + (index + 1);
                if (!busy)
                    Hit(id, xx, yy, cellWidth, rowHeight);
                bool activeMove = ply == index + 1;
                if (activeMove || hover == id)
                    Box(activeMove ? Blue : HoverTint, xx, yy, cellWidth, rowHeight);
                string move = paths[index].Length > 11 ? Short(history[index]) : Label(paths[index]);
                T(move, xx + 8, yy, cellWidth - 8, rowHeight, 16,
                  activeMove ? Color.White : index >= ply ? Muted : TextColor, activeMove);
            }
        }
        if (RowCount() > visibleRows)
        {
            float unit = historyBounds.Height / RowCount();
            Box(C(0xbebcb7), x + w - 3, historyBounds.Top + first * unit, 3, visibleRows * unit);
        }
        int nav = y + h - 46;
        Box(Line, x, nav - 1, w, 1);
        NavIcon("first", "\uE892", x + 3, nav, ply > 0);
        NavIcon("back", "\uE76B", x + 47, nav, ply > 0);
        T(ply + "  /  " + history.Count, x + 91, nav, w - 182, 44, 15, Muted, true, 1);
        NavIcon("forward", "\uE76C", x + w - 91, nav, ply < history.Count);
        NavIcon("last", "\uE893", x + w - 47, nav, ply < history.Count);
    }

    string Description()
    {
        if (message != "")
            return message;
        if (!Playing)
            return status == "white" || status == "black" ? "No legal moves left"
                   : status == "repetition"               ? "Threefold repetition"
                   : status == "25-move"                  ? "25 moves by each side"
                                                          : "Endgame move limit";
        if (thinking)
            return "Searching for " + Side.ToLowerInvariant() + "   ·   " + ThreadLabel;
        if (selected > 0)
            return "Choose a highlighted square.";
        if (legal.Length > 0 && legal[0].Contains("x"))
        {
            int n = legal[0].Split('x').Length - 2;
            return "Capture required   ·   " + n + (n == 1 ? " piece" : " pieces");
        }
        return legal.Length + (legal.Length == 1 ? " legal move" : " legal moves") +
               (wdl == "" ? "" : "   ·   Table " + (wdl == "0" ? "draw" : wdl == "1" ? "win" : "loss"));
    }

    void PlayControls(int y)
    {
        int x = RX + 15, w = sideWidth - 30;
        Card(RX, y, sideWidth, 142);
        T(Title, x, y + 9, w, 34, 21, TextColor, true);
        T(Description(), x, y + 43, w, 26, 15, Muted);
        string primary = watch       ? "Pause match"
                         : thinking  ? "Stop search"
                         : !Playing  ? "New game"
                         : mode >= 3 ? "Run match"
                         : !Human    ? "Play engine move"
                                     : "Find best move";
        bool play = preview != "" && !thinking;
        Button(watch ? "pause" : "main", play ? "Search again" : primary,
               x, y + 83, play ? w / 2 - 4 : w, 43, !play, !busy || thinking || watch);
        if (play)
            Button("commit", "Play " + Short(preview), x + w / 2 + 4, y + 83, w / 2 - 4, 43, true, !busy);
    }

    void Sidebars()
    {
        int y = BY;
        if (compact)
        {
            Card(RX, y, sideWidth, 42);
            Choice("sideMode", Modes[mode], "", RX, y, sideWidth - 118, 42);
            Box(Line, RX + sideWidth - 118, y + 6, 1, 30);
            Choice("speed", Times[clockIndex] + " s", "clock", RX + sideWidth - 117, y, 117, 42);
            y += 54;
            AnalysisInfo(RX, BY + Extent - 150, sideWidth);
        }
        else
            GameInfo();

        int bottom = BY + Extent - (compact ? 162 : 0);
        Player(flipped, y);
        DrawHistory(y + 67, bottom - y - 288);
        Player(!flipped, bottom - 209);
        PlayControls(bottom - 142);
    }

    void Draw(Graphics canvas, int width, int height)
    {
        if (width <= 0 || height <= 0)
            return;
        g = canvas;
        hits.Clear();
        compact = width < height * 1.54f;
        int logicalWidth = compact ? CompactWidth : W;
        BX = compact ? 18 : 268;
        RX = BX + Extent + 36;
        sideWidth = logicalWidth - RX - 20;
        scale = Math.Min(width / (float)logicalWidth, height / (float)H);
        left = (width - logicalWidth * scale) / 2;
        top = (height - H * scale) / 2;
        g.Clear(Bg);
        using (var fade = new LinearGradientBrush(new Point(0, 0), new Point(0, height),
                                                  C(0xe1dfdb), Bg))
            g.FillRectangle(fade, 0, 0, width, height);
        g.TranslateTransform(left, top);
        g.ScaleTransform(scale, scale);
        g.SmoothingMode = SmoothingMode.AntiAlias;
        g.TextRenderingHint = System.Drawing.Text.TextRenderingHint.AntiAliasGridFit;
        Header(logicalWidth);
        DrawBoard();
        Sidebars();
        g.ResetTransform();
    }

    protected override void OnPaint(PaintEventArgs e)
    {
        Draw(e.Graphics, ClientSize.Width, ClientSize.Height);
    }

    PointF Logical(Point p)
    {
        return new PointF((p.X - left) / scale, (p.Y - top) / scale);
    }

    string Target(Point p)
    {
        var at = Logical(p);
        foreach (var hit in hits)
            if (hit.Value.Contains(at))
                return hit.Key;
        return "";
    }

    int SquareAt(PointF point)
    {
        int col = (int)Math.Floor((point.X - BX) / S);
        int row = (int)Math.Floor((point.Y - BY) / S);
        if (col < 0 || row < 0 || col >= 10 || row >= 10 || (row + col) % 2 == 0)
            return 0;
        int sq = row * 5 + col / 2 + 1;
        return flipped ? 51 - sq : sq;
    }

    Color MarkColor()
    {
        if ((ModifierKeys & Keys.Shift) != 0)
            return Color.FromArgb(185, 200, 46, 32);
        if ((ModifierKeys & Keys.Control) != 0)
            return Color.FromArgb(185, 18, 85, 189);
        return Color.FromArgb(176, 30, 119, 21);
    }

    void CancelGesture()
    {
        held = markStart = 0;
        dragging = deselect = false;
        if (Capture)
            Capture = false;
    }

    protected override void OnMouseCaptureChanged(EventArgs e)
    {
        base.OnMouseCaptureChanged(e);
        if (!Capture && (held != 0 || markStart != 0))
        {
            CancelGesture();
            Invalidate();
        }
    }

    protected override void OnMouseMove(MouseEventArgs e)
    {
        pointer = Logical(e.Location);
        if (held > 0 && (Math.Abs(pointer.X - pressed.X) > 5 || Math.Abs(pointer.Y - pressed.Y) > 5))
            dragging = true;
        string next = Target(e.Location);
        if (hover != next || dragging || markStart != 0)
        {
            hover = next;
            Invalidate();
        }
        int sq = SquareAt(pointer);
        bool canClick = sq == 0 ? hover != "" : !busy && Human && Playing &&
            legal.Any(m => From(m) == sq || (From(m) == selected && To(m) == sq));
        Cursor = markStart > 0 ? Cursors.Cross : dragging || canClick ? Cursors.Hand : Cursors.Default;
    }

    protected override void OnMouseLeave(EventArgs e)
    {
        base.OnMouseLeave(e);
        hover = "";
        Invalidate();
    }

    protected override void OnMouseDown(MouseEventArgs e)
    {
        pressed = pointer = Logical(e.Location);
        int sq = SquareAt(pointer);
        if (e.Button == MouseButtons.Right && sq != 0 && held == 0)
        {
            markStart = sq;
            Capture = true;
            Invalidate();
            return;
        }
        if (e.Button != MouseButtons.Left || markStart != 0)
            return;
        if (marks.Count > 0)
        {
            marks.Clear();
            Invalidate();
        }
        if (sq == 0)
        {
            string id = Target(e.Location);
            if (id == "")
            {
                selected = 0;
                Invalidate();
            }
            else
                Act(id);
            return;
        }
        if (busy || !Human || !Playing)
            return;

        // A capture can finish back on the moving piece's starting square.
        bool landing = selected > 0 && legal.Any(m => From(m) == selected && To(m) == sq);
        if (!landing && legal.Any(m => From(m) == sq))
        {
            held = sq;
            Capture = true;
            deselect = selected == sq;
            if (deselect)
                return;
        }
        Act("sq" + sq);
    }

    protected override void OnMouseUp(MouseEventArgs e)
    {
        pointer = Logical(e.Location);
        int sq = SquareAt(pointer);
        if (e.Button == MouseButtons.Right && markStart != 0)
        {
            if (sq != 0)
            {
                int key = markStart * 100 + sq;
                Color ink = MarkColor();
                Color previous;
                if (marks.TryGetValue(key, out previous) && ink == previous)
                    marks.Remove(key);
                else
                    marks[key] = ink;
            }
            CancelGesture();
            Cursor = Cursors.Default;
            Invalidate();
        }
        else if (e.Button == MouseButtons.Left && held != 0)
        {
            bool drop = dragging && legal.Any(m => From(m) == held && To(m) == sq);
            if (!dragging && deselect)
                selected = 0;
            CancelGesture();
            if (drop && !busy)
                Act("sq" + sq);
            Invalidate();
        }
    }

    protected override void OnMouseWheel(MouseEventArgs e)
    {
        if (!historyBounds.Contains(Logical(e.Location)) || RowCount() <= visibleRows)
            return;
        scrollRow = Math.Max(0, Math.Min(RowCount() - visibleRows, scrollRow - 3 * Math.Sign(e.Delta)));
        Invalidate();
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
                CancelGesture();
                marks.Clear();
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

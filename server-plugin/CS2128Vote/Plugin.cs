// CS2 128-Tick Vote - !rtv (rock the vote) and !rtg (rock the gamemode) for the CS2 128-Tick Server Launcher.
// Also: infinite ammo in deathmatch and 1v1 arenas, without sv_cheats.
// Same rules as the CS:GO pack: 60 % of the players, up to 6 maps of the current mode (or 8 modes) plus "Stay",
// no vote during a live competitive / wingman match.
//
// Files (written by the launcher, in game/csgo/cfg/cs2launcher/):
//   maps.txt    mode <TAB> map <TAB> workshop id (0 = map on the server) <TAB> in vote (1/0) <TAB> title
//   state.txt   mode=<mode> (the mode the launcher started) ; launcher=1
//   switch.txt  written here: mode <TAB> map <TAB> workshop id - the launcher restarts the server in that mode
// GPLv3, part of https://github.com/Casio-Byte/CS2-128-tick

using CounterStrikeSharp.API;
using CounterStrikeSharp.API.Core;
using CounterStrikeSharp.API.Core.Attributes.Registration;
using CounterStrikeSharp.API.Modules.Commands;
using CounterStrikeSharp.API.Modules.Cvars;
using CounterStrikeSharp.API.Modules.Menu;
using CounterStrikeSharp.API.Modules.Utils;
using Microsoft.Extensions.Logging;

namespace CS2128Vote;

public class MapEntry
{
    public string Mode = "", Map = "", Title = "";
    public ulong Workshop;
    public bool InVote;
    public string Label => string.IsNullOrEmpty(Title) ? Map : Title;
}

public class VotePlugin : BasePlugin
{
    public override string ModuleName => "CS2 128-Tick Vote";
    public override string ModuleVersion => "1.0.0";
    public override string ModuleAuthor => "Casio-Byte";
    public override string ModuleDescription => "!rtv and !rtg for the CS2 128-Tick Server Launcher; infinite ammo in deathmatch / arenas";

    public FakeConVar<bool> RtvEnabled = new("cs2l_rtv_enabled", "1 = !rtv and !rtg allowed", true);
    public FakeConVar<float> RtvRatio = new("cs2l_rtv_ratio", "share of players needed to start a vote", 0.6f);
    public FakeConVar<int> VoteTime = new("cs2l_vote_time", "seconds a vote stays open", 20);

    static readonly string[] Modes = { "competitive", "wingman", "practice", "retakes", "deathmatch", "arenas" };
    static readonly Dictionary<string, string> ModeNames = new()
    {
        ["competitive"] = "Competitive", ["wingman"] = "Wingman", ["practice"] = "Practice",
        ["retakes"] = "Retakes", ["deathmatch"] = "Deathmatch", ["arenas"] = "1v1 Arenas",
    };

    string _dir = "";
    string _mode = "competitive";
    bool _launcher;
    List<MapEntry> _maps = new();
    readonly HashSet<ulong> _rtv = new(), _rtg = new();
    DateTime _mapStart = DateTime.UtcNow, _nextVoteAllowed = DateTime.UtcNow;
    bool _voteRunning;
    ulong _pendingWorkshop;                       // workshop map we changed to: its file name is learned on load
    readonly Dictionary<ulong, string> _workshopNames = new();

    public override void Load(bool hotReload)
    {
        // ModuleDirectory = csgo/addons/counterstrikesharp/plugins/CS2128Vote
        var csgo = Path.GetFullPath(Path.Combine(ModuleDirectory, "..", "..", "..", ".."));
        _dir = Path.Combine(csgo, "cfg", "cs2launcher");
        RegisterListener<Listeners.OnMapStart>(OnMapStart);
        AddCommandListener("say", OnSay);
        AddCommandListener("say_team", OnSay);
        ReadFiles();
        ApplyAmmo();
        if (hotReload) _mapStart = DateTime.UtcNow.AddSeconds(-60);
    }

    // ------------------------------------------------------------------ infinite ammo (deathmatch, arenas)
    // sv_infinite_ammo is cheat-protected; turning sv_cheats on would unlock noclip etc. for everyone, so the cheat flag is
    // taken off this one ConVar instead. Other modes get it back, switched off.
    void ApplyAmmo()
    {
#pragma warning disable CS0618 // the untyped ConVar is only used for the flags; the value is set as a console command
        var cv = ConVar.Find("sv_infinite_ammo");
        if (cv == null) { Logger.LogWarning("sv_infinite_ammo not found"); return; }
        bool on = _mode is "deathmatch" or "arenas";
        try
        {
            if (on) { cv.Flags &= ~ConVarFlags.FCVAR_CHEAT; Server.ExecuteCommand("sv_infinite_ammo 1"); }
            else if (!cv.Flags.HasFlag(ConVarFlags.FCVAR_CHEAT)) { Server.ExecuteCommand("sv_infinite_ammo 0"); AddTimer(0.5f, () => cv.Flags |= ConVarFlags.FCVAR_CHEAT); }
        }
        catch (Exception e) { Logger.LogError(e, "setting sv_infinite_ammo"); }
#pragma warning restore CS0618
    }

    // ------------------------------------------------------------------ files
    void ReadFiles()
    {
        _maps = new List<MapEntry>();
        try
        {
            var mp = Path.Combine(_dir, "maps.txt");
            if (File.Exists(mp))
                foreach (var raw in File.ReadAllLines(mp))
                {
                    if (raw.Length == 0 || raw[0] == '#') continue;
                    var f = raw.Split('\t');
                    if (f.Length < 4) continue;
                    _maps.Add(new MapEntry
                    {
                        Mode = f[0].Trim().ToLowerInvariant(), Map = f[1].Trim(),
                        Workshop = ulong.TryParse(f[2].Trim(), out var w) ? w : 0,
                        InVote = f[3].Trim() == "1", Title = f.Length > 4 ? f[4].Trim() : "",
                    });
                }
            var sp = Path.Combine(_dir, "state.txt");
            _launcher = false;
            if (File.Exists(sp))
                foreach (var raw in File.ReadAllLines(sp))
                {
                    var kv = raw.Split('=', 2);
                    if (kv.Length != 2) continue;
                    if (kv[0].Trim() == "mode" && Array.IndexOf(Modes, kv[1].Trim()) >= 0) _mode = kv[1].Trim();
                    if (kv[0].Trim() == "launcher") _launcher = kv[1].Trim() == "1";
                }
            var wn = Path.Combine(_dir, "workshop_names.txt");
            if (File.Exists(wn))
                foreach (var raw in File.ReadAllLines(wn))
                {
                    var f = raw.Split('\t');
                    if (f.Length == 2 && ulong.TryParse(f[0], out var id)) _workshopNames[id] = f[1];
                }
        }
        catch (Exception e) { Logger.LogError(e, "reading {Dir}", _dir); }
    }

    void OnMapStart(string map)
    {
        _rtv.Clear(); _rtg.Clear(); _voteRunning = false;
        _mapStart = DateTime.UtcNow; _nextVoteAllowed = DateTime.UtcNow;
        ReadFiles();
        ApplyAmmo();
        AddTimer(3, ApplyAmmo);            // after the mode cfgs and the other plugins' settings
        if (_pendingWorkshop != 0)
        {
            _workshopNames[_pendingWorkshop] = map;
            try { File.WriteAllLines(Path.Combine(_dir, "workshop_names.txt"), _workshopNames.Select(kv => $"{kv.Key}\t{kv.Value}")); } catch { }
            _pendingWorkshop = 0;
        }
    }

    // ------------------------------------------------------------------ helpers
    static List<CCSPlayerController> Humans() =>
        Utilities.GetPlayers().Where(p => p is { IsValid: true, IsBot: false, IsHLTV: false } &&
                                          p.Connected == PlayerConnectedState.Connected).ToList();

    static void All(string msg) => Server.PrintToChatAll($" {ChatColors.Green}[Vote]{ChatColors.Default} {msg}");
    static void Tell(CCSPlayerController p, string msg) => p.PrintToChat($" {ChatColors.Green}[Vote]{ChatColors.Default} {msg}");

    int Needed() => Math.Max(1, (int)Math.Ceiling(Humans().Count * Math.Clamp(RtvRatio.Value, 0.01f, 1f)));

    bool IsCurrent(MapEntry m)
    {
        var cur = Server.MapName;
        if (string.Equals(m.Map, cur, StringComparison.OrdinalIgnoreCase)) return true;
        return m.Workshop != 0 && _workshopNames.TryGetValue(m.Workshop, out var n) && string.Equals(n, cur, StringComparison.OrdinalIgnoreCase);
    }

    List<MapEntry> VoteMaps(string mode) => _maps.Where(m => m.Mode == mode && m.InVote).ToList();

    // live competitive / wingman match (MatchZy: warmup until everyone is ready, then knife round and live)
    string? Blocked()
    {
        if (!RtvEnabled.Value) return "Voting is switched off on this server.";
        if (_mode is "competitive" or "wingman")
        {
            var rules = Utilities.FindAllEntitiesByDesignerName<CCSGameRulesProxy>("cs_gamerules").FirstOrDefault()?.GameRules;
            if (rules != null && !rules.WarmupPeriod) return "Not during a live match.";
        }
        if (_voteRunning) return "A vote is already running.";
        var wait = (_mapStart.AddSeconds(30) > _nextVoteAllowed ? _mapStart.AddSeconds(30) : _nextVoteAllowed) - DateTime.UtcNow;
        if (wait > TimeSpan.Zero) return $"Voting opens in {Math.Ceiling(wait.TotalSeconds)} s.";
        return null;
    }

    // ------------------------------------------------------------------ chat words without ! (rtv, rock the vote ...)
    HookResult OnSay(CCSPlayerController? player, CommandInfo info)
    {
        if (player == null || !player.IsValid) return HookResult.Continue;
        var t = info.GetArg(1).Trim().ToLowerInvariant();
        switch (t)
        {
            case "rtv": case "rock the vote": Server.NextFrame(() => Rtv(player)); break;
            case "unrtv": Server.NextFrame(() => UnRtv(player)); break;
            case "rtg": case "rock the gamemode": case "rock the game mode": Server.NextFrame(() => Rtg(player)); break;
            case "unrtg": Server.NextFrame(() => UnRtg(player)); break;
        }
        return HookResult.Continue;
    }

    [ConsoleCommand("css_rtv", "Rock the vote: ask for a map change")]
    public void CmdRtv(CCSPlayerController? player, CommandInfo info) { if (player != null) Rtv(player); }
    [ConsoleCommand("css_unrtv", "Take your !rtv back")]
    public void CmdUnRtv(CCSPlayerController? player, CommandInfo info) { if (player != null) UnRtv(player); }
    [ConsoleCommand("css_rtg", "Rock the gamemode: ask for a game mode change")]
    public void CmdRtg(CCSPlayerController? player, CommandInfo info) { if (player != null) Rtg(player); }
    [ConsoleCommand("css_unrtg", "Take your !rtg back")]
    public void CmdUnRtg(CCSPlayerController? player, CommandInfo info) { if (player != null) UnRtg(player); }

    [GameEventHandler]
    public HookResult OnDisconnect(EventPlayerDisconnect ev, GameEventInfo info)
    {
        var p = ev.Userid;
        if (p != null) { _rtv.Remove(p.SteamID); _rtg.Remove(p.SteamID); }
        return HookResult.Continue;
    }

    // ------------------------------------------------------------------ !rtv
    void Rtv(CCSPlayerController p)
    {
        var why = Blocked(); if (why != null) { Tell(p, why); return; }
        if (VoteMaps(_mode).Count(m => !IsCurrent(m)) == 0) { Tell(p, $"There are no other {ModeNames[_mode]} maps in the vote."); return; }
        if (!_rtv.Add(p.SteamID)) { Tell(p, $"You already voted ({_rtv.Count}/{Needed()}). !unrtv takes it back."); return; }
        All($"{p.PlayerName} wants a map change ({_rtv.Count}/{Needed()}). Type !rtv to join.");
        if (_rtv.Count >= Needed()) MapVote(_mode, keepCurrent: false);
    }
    void UnRtv(CCSPlayerController p) { if (_rtv.Remove(p.SteamID)) All($"{p.PlayerName} took back their !rtv ({_rtv.Count}/{Needed()})."); }

    // ------------------------------------------------------------------ !rtg
    void Rtg(CCSPlayerController p)
    {
        var why = Blocked(); if (why != null) { Tell(p, why); return; }
        if (!_launcher) { Tell(p, "!rtg needs the CS2 128-Tick Server Launcher (it restarts the server in the new mode)."); return; }
        if (!Modes.Any(m => m != _mode && VoteMaps(m).Count > 0)) { Tell(p, "No other game mode has maps in the vote."); return; }
        if (!_rtg.Add(p.SteamID)) { Tell(p, $"You already voted ({_rtg.Count}/{Needed()}). !unrtg takes it back."); return; }
        All($"{p.PlayerName} wants a different game mode ({_rtg.Count}/{Needed()}). Type !rtg to join.");
        if (_rtg.Count >= Needed()) ModeVote();
    }
    void UnRtg(CCSPlayerController p) { if (_rtg.Remove(p.SteamID)) All($"{p.PlayerName} took back their !rtg ({_rtg.Count}/{Needed()})."); }

    // ------------------------------------------------------------------ votes
    void RunVote(string title, List<string> options, Action<int> done)
    {
        _voteRunning = true;
        var choice = new Dictionary<ulong, int>();
        var secs = Math.Clamp(VoteTime.Value, 5, 120);
        foreach (var h in Humans())
        {
            var menu = new ChatMenu($"{title} ({secs} s)");
            for (int i = 0; i < options.Count; i++)
            {
                int k = i;
                menu.AddMenuOption(options[i], (pl, opt) => { choice[pl.SteamID] = k; Tell(pl, $"You voted: {options[k]}"); });
            }
            MenuManager.OpenChatMenu(h, menu);
        }
        All($"{title}: type !1 - !{options.Count} ({secs} s).");
        AddTimer(secs, () =>
        {
            _voteRunning = false;
            var counts = new int[options.Count];
            foreach (var v in choice.Values) counts[v]++;
            int best = counts.Max();
            int winner;
            if (best == 0) winner = options.Count - 1;                 // nobody voted: the last option is always "Stay"
            else
            {
                var top = Enumerable.Range(0, counts.Length).Where(i => counts[i] == best).ToList();
                winner = top[Random.Shared.Next(top.Count)];          // tie: random among the top
            }
            All($"Result: {ChatColors.Lime}{options[winner]}{ChatColors.Default} ({counts[winner]} vote{(counts[winner] == 1 ? "" : "s")}).");
            done(winner);
        });
    }

    void MapVote(string mode, bool keepCurrent)
    {
        _rtv.Clear();
        var pool = VoteMaps(mode).Where(m => !IsCurrent(m)).OrderBy(_ => Random.Shared.Next()).Take(6).ToList();
        var labels = pool.Select(m => m.Label).ToList();
        bool sameMode = mode == _mode;
        var stay = sameMode ? "Stay on this map" : $"Keep {Server.MapName}";
        bool offerKeep = sameMode || (keepCurrent && VoteMaps(mode).Any(IsCurrent));
        if (offerKeep) labels.Add(stay); else labels.Add("Cancel (stay in this mode)");
        RunVote(sameMode ? "Next map" : $"{ModeNames[mode]} map", labels, w =>
        {
            if (w >= pool.Count)
            {
                if (sameMode || !offerKeep) { _nextVoteAllowed = DateTime.UtcNow.AddMinutes(3); return; }
                SwitchMode(mode, new MapEntry { Mode = mode, Map = Server.MapName });       // keep the map, change the mode
                return;
            }
            if (sameMode) ChangeMap(pool[w]); else SwitchMode(mode, pool[w]);
        });
    }

    void ModeVote()
    {
        _rtg.Clear();
        var modes = Modes.Where(m => m != _mode && VoteMaps(m).Count > 0).Take(8).ToList();
        var labels = modes.Select(m => ModeNames[m]).ToList();
        labels.Add("Stay in " + ModeNames[_mode]);
        RunVote("Next game mode", labels, w =>
        {
            if (w >= modes.Count) { _nextVoteAllowed = DateTime.UtcNow.AddMinutes(3); return; }
            AddTimer(2, () => MapVote(modes[w], keepCurrent: true));
        });
    }

    // ------------------------------------------------------------------ changing
    void ChangeMap(MapEntry m)
    {
        All($"Changing to {m.Label} in 5 s.");
        AddTimer(5, () =>
        {
            if (m.Workshop != 0) { _pendingWorkshop = m.Workshop; Server.ExecuteCommand($"host_workshop_map {m.Workshop}"); }
            else Server.ExecuteCommand($"changelevel {m.Map}");
        });
    }

    void SwitchMode(string mode, MapEntry m)
    {
        try
        {
            Directory.CreateDirectory(_dir);
            File.WriteAllText(Path.Combine(_dir, "switch.txt"), $"{mode}\t{m.Map}\t{m.Workshop}\n");
        }
        catch (Exception e) { Logger.LogError(e, "writing switch.txt"); All("Could not switch the game mode (see the server log)."); return; }
        All($"Switching to {ModeNames[mode]} on {m.Label}: the server restarts in 5 s. Reconnect in about a minute (console: {ChatColors.Lime}retry{ChatColors.Default}).");
        AddTimer(5, () => Server.ExecuteCommand("quit"));
    }
}

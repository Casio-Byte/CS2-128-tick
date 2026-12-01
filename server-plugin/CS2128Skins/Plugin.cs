// CS2 128-Tick Skins - weapon skins, knives, gloves, agents, stickers, name tags, preset sets and !gen
// for the CS2 128-Tick Server Launcher. Same commands as the CS:GO Legacy Server Pack's loadout plugin.
// Every player's loadout is saved to addons/counterstrikesharp/configs/plugins/CS2128Skins/players/<SteamID64>.json
//
// Data:
//   data/items.json     weapons, skins, agents and stickers, generated from ByMykel's CSGO-API (MIT) by tools/gen_skins_data.py
//   data/presets.json   the preset sets (configs/plugins/CS2128Skins/presets.json overrides it if it exists)
//   data/gamedata.json  signature of CAttributeList::SetOrAddAttributeValueByName. The signature is the one
//                       published by cs2-WeaponPaints (Nereziel, https://github.com/Nereziel/cs2-WeaponPaints).
//                       No WeaponPaints code is used here.
//
// For your own LAN / -insecure servers. Valve's server guidelines do not allow servers to fake inventory items:
// a GSLT can be banned for it on internet servers. The launcher can switch this plugin off.
// MIT, part of https://github.com/Casio-Byte/CS2-128-tick

using System.Runtime.InteropServices;
using System.Text.Json;
using System.Text.Json.Serialization;
using CounterStrikeSharp.API;
using CounterStrikeSharp.API.Core;
using CounterStrikeSharp.API.Core.Attributes.Registration;
using CounterStrikeSharp.API.Modules.Commands;
using CounterStrikeSharp.API.Modules.Memory.DynamicFunctions;
using CounterStrikeSharp.API.Modules.Menu;
using CounterStrikeSharp.API.Modules.Timers;
using CounterStrikeSharp.API.Modules.Utils;
using Microsoft.Extensions.Logging;

namespace CS2128Skins;

public class Weapon { public int Def; public string Cls = "", Name = "", Cat = ""; }
public class Skin { public int Def, Paint; public string Name = ""; public float Min, Max = 1; public bool Legacy; }
public class Agent { public string Name = "", Team = "", Model = ""; }

public class SkinSel
{
    public int Paint { get; set; }
    public int Seed { get; set; }
    public float Wear { get; set; } = 0.0001f;
    public string NameTag { get; set; } = "";
    public int[] Stickers { get; set; } = new int[5];
    public float[] StickerWear { get; set; } = new float[5];
}

public class Loadout
{
    public int Knife { get; set; }                      // item definition index, 0 = default knife
    public int Gloves { get; set; }                     // 0 = default gloves
    public string AgentT { get; set; } = "";            // model path, "" = default
    public string AgentCT { get; set; } = "";
    public Dictionary<int, SkinSel> Skins { get; set; } = new();   // by item definition index (guns, knives, gloves)
}

public class PresetWeapon { public int Def { get; set; } public int Paint { get; set; } public int Seed { get; set; } public int[] Stickers { get; set; } = []; }
public class Preset
{
    public string Name { get; set; } = "";
    public string Description { get; set; } = "";
    public int Knife { get; set; }
    [JsonPropertyName("knife_paint")] public int KnifePaint { get; set; }
    [JsonPropertyName("knife_seed")] public int KnifeSeed { get; set; }
    public int Glove { get; set; }
    [JsonPropertyName("glove_paint")] public int GlovePaint { get; set; }
    [JsonPropertyName("glove_seed")] public int GloveSeed { get; set; }
    public List<PresetWeapon> Weapons { get; set; } = new();
}

public class SkinsPlugin : BasePlugin
{
    public override string ModuleName => "CS2 128-Tick Skins";
    public override string ModuleVersion => "1.0.0";
    public override string ModuleAuthor => "Casio-Byte";
    public override string ModuleDescription => "!ws skins, knives, gloves, agents, stickers, presets and !gen - saved per player";

    const string P = " \x04[Skins]\x01 ";
    const ulong SteamId64Base = 76561197960265728UL;
    const string GloveBodygroup = "first_or_third_person";
    static readonly string[] Cats = { "Pistols", "Rifles", "SMGs", "Heavy", "Equipment" };
    static readonly (string Name, float Lo, float Hi, float Pick)[] Wears =
    {
        ("Factory New", 0f, 0.07f, 0.0001f), ("Minimal Wear", 0.07f, 0.15f, 0.10f), ("Field-Tested", 0.15f, 0.38f, 0.25f),
        ("Well-Worn", 0.38f, 0.45f, 0.41f), ("Battle-Scarred", 0.45f, 1f, 0.70f),
    };
    static readonly JsonSerializerOptions JsonOut = new() { WriteIndented = true };
    static readonly JsonSerializerOptions JsonIn = new() { PropertyNameCaseInsensitive = true };

    readonly Dictionary<int, Weapon> _weapons = new();
    readonly Dictionary<int, List<Skin>> _skins = new();
    readonly List<Agent> _agents = new();
    readonly List<(int Id, string Name)> _stickers = new();
    readonly Dictionary<int, string> _stickerName = new();
    List<Preset> _presets = new();
    readonly Dictionary<ulong, Loadout> _lo = new();
    MemoryFunctionVoid<nint, string, float>? _setAttr;
    ulong _nextItemId = 65578;
    string _saveDir = "";

    public override void Load(bool hotReload)
    {
        LoadItems();
        LoadPresets();
        LoadSignature();
        _saveDir = Path.GetFullPath(Path.Combine(ModuleDirectory, "..", "..", "configs", "plugins", "CS2128Skins", "players"));
        Directory.CreateDirectory(_saveDir);

        RegisterListener<Listeners.OnMapStart>(_ => _nextItemId = 65578);
        RegisterListener<Listeners.OnEntitySpawned>(OnEntitySpawned);
        RegisterEventHandler<EventPlayerConnectFull>((e, _) => { if (e.Userid is { IsValid: true } p) LoadPlayer(p); return HookResult.Continue; });
        RegisterEventHandler<EventPlayerDisconnect>((e, _) => { if (e.Userid is { IsValid: true, IsBot: false } p) _lo.Remove(p.SteamID); return HookResult.Continue; });
        RegisterEventHandler<EventPlayerSpawn>(OnPlayerSpawn);
        if (hotReload) foreach (var p in Utilities.GetPlayers()) LoadPlayer(p);
    }

    // ------------------------------------------------------------------ data
    void LoadItems()
    {
        var path = Path.Combine(ModuleDirectory, "data", "items.json");
        if (!File.Exists(path)) { Logger.LogError("CS2128Skins: {Path} is missing - copy the whole plugin folder", path); return; }
        using var doc = JsonDocument.Parse(File.ReadAllText(path));
        var r = doc.RootElement;
        foreach (var w in r.GetProperty("weapons").EnumerateArray())
        {
            var x = new Weapon { Def = w.GetProperty("def").GetInt32(), Cls = w.GetProperty("cls").GetString()!, Name = w.GetProperty("name").GetString()!, Cat = w.GetProperty("cat").GetString()! };
            _weapons[x.Def] = x;
        }
        foreach (var s in r.GetProperty("skins").EnumerateArray())
        {
            var x = new Skin
            {
                Def = s.GetProperty("def").GetInt32(), Paint = s.GetProperty("paint").GetInt32(), Name = s.GetProperty("name").GetString()!,
                Min = (float)s.GetProperty("min").GetDouble(), Max = (float)s.GetProperty("max").GetDouble(), Legacy = s.GetProperty("legacy").GetBoolean(),
            };
            if (!_skins.TryGetValue(x.Def, out var l)) _skins[x.Def] = l = new List<Skin>();
            l.Add(x);
        }
        foreach (var a in r.GetProperty("agents").EnumerateArray())
            _agents.Add(new Agent { Name = a.GetProperty("name").GetString()!, Team = a.GetProperty("team").GetString()!, Model = a.GetProperty("model").GetString()! });
        foreach (var s in r.GetProperty("stickers").EnumerateArray())
        {
            int id = s[0].GetInt32(); string n = s[1].GetString()!;
            _stickers.Add((id, n)); _stickerName[id] = n;
        }
        Logger.LogInformation("CS2128Skins: {W} weapons, {S} skins, {A} agents, {T} stickers", _weapons.Count, _skins.Sum(k => k.Value.Count), _agents.Count, _stickers.Count);
    }

    void LoadPresets()
    {
        var custom = Path.GetFullPath(Path.Combine(ModuleDirectory, "..", "..", "configs", "plugins", "CS2128Skins", "presets.json"));
        var path = File.Exists(custom) ? custom : Path.Combine(ModuleDirectory, "data", "presets.json");
        try
        {
            using var doc = JsonDocument.Parse(File.ReadAllText(path));
            _presets = doc.RootElement.GetProperty("presets").Deserialize<List<Preset>>(JsonIn) ?? new();
        }
        catch (Exception ex) { Logger.LogWarning("CS2128Skins: presets not loaded from {Path}: {Msg}", path, ex.Message); }
    }

    void LoadSignature()
    {
        try
        {
            using var doc = JsonDocument.Parse(File.ReadAllText(Path.Combine(ModuleDirectory, "data", "gamedata.json")));
            var sig = doc.RootElement.GetProperty("CAttributeList_SetOrAddAttributeValueByName").GetProperty("signatures")
                .GetProperty(RuntimeInformation.IsOSPlatform(OSPlatform.Windows) ? "windows" : "linux").GetString()!;
            _setAttr = new MemoryFunctionVoid<nint, string, float>(sig);
        }
        catch (Exception ex)
        {
            _setAttr = null;
            Logger.LogError("CS2128Skins: the skin function was not found in this CS2 build ({Msg}). Menus and saves still work; " +
                            "skins show again once data/gamedata.json has a signature for this build.", ex.Message);
        }
    }

    // ------------------------------------------------------------------ saves
    Loadout? Get(CCSPlayerController p) => p is { IsValid: true, IsBot: false } && _lo.TryGetValue(p.SteamID, out var l) ? l : null;

    void LoadPlayer(CCSPlayerController p)
    {
        if (p.IsBot || p.SteamID == 0) return;
        var f = Path.Combine(_saveDir, p.SteamID + ".json");
        Loadout lo = new();
        try { if (File.Exists(f)) lo = JsonSerializer.Deserialize<Loadout>(File.ReadAllText(f), JsonIn) ?? new(); }
        catch (Exception ex) { Logger.LogWarning("CS2128Skins: {File} unreadable ({Msg}) - starting a new loadout", f, ex.Message); }
        foreach (var s in lo.Skins.Values)
        {
            if (s.Stickers.Length != 5) s.Stickers = s.Stickers.Concat(new int[5]).Take(5).ToArray();
            if (s.StickerWear.Length != 5) s.StickerWear = s.StickerWear.Concat(new float[5]).Take(5).ToArray();
        }
        _lo[p.SteamID] = lo;
    }

    void Save(CCSPlayerController p)
    {
        var lo = Get(p); if (lo == null) return;
        try
        {
            var f = Path.Combine(_saveDir, p.SteamID + ".json");
            File.WriteAllText(f + ".tmp", JsonSerializer.Serialize(lo, JsonOut));
            File.Move(f + ".tmp", f, true);
        }
        catch (Exception ex) { Logger.LogWarning("CS2128Skins: could not save {Id}: {Msg}", p.SteamID, ex.Message); }
    }

    // ------------------------------------------------------------------ applying
    static bool IsKnife(string? cls) => cls != null && (cls.Contains("knife") || cls.Contains("bayonet"));
    static float Bits(int v) => BitConverter.Int32BitsToSingle(v);

    Skin? FindSkin(int def, int paint) => _skins.TryGetValue(def, out var l) ? l.FirstOrDefault(s => s.Paint == paint) : null;

    void SetAttr(CAttributeList list, string name, float value)
    {
        if (_setAttr == null) return;
        try { _setAttr.Invoke(list.Handle, name, value); }
        catch (Exception ex) { Logger.LogWarning("CS2128Skins: attribute {Name}: {Msg}", name, ex.Message); }
    }

    void NewItemId(CEconItemView item)
    {
        var id = _nextItemId++;
        item.ItemID = id; item.ItemIDLow = (uint)(id & 0xFFFFFFFF); item.ItemIDHigh = (uint)(id >> 32);
    }

    CCSPlayerController? OwnerOf(CBasePlayerWeapon w)
    {
        if (w.OriginalOwnerXuidLow != 0)
        {
            var sid = SteamId64Base + w.OriginalOwnerXuidLow;
            var p = Utilities.GetPlayers().FirstOrDefault(x => x.SteamID == sid);
            if (p != null) return p;
        }
        var pawn = w.OwnerEntity.Value?.As<CCSPlayerPawn>();
        return pawn is { IsValid: true } ? pawn.Controller.Value?.As<CCSPlayerController>() : null;
    }

    void OnEntitySpawned(CEntityInstance ent)
    {
        if (ent.DesignerName == null || !ent.DesignerName.StartsWith("weapon_")) return;
        var h = ent.Handle;
        Server.NextWorldUpdate(() =>
        {
            try
            {
                var w = new CBasePlayerWeapon(h);
                if (!w.IsValid) return;
                var p = OwnerOf(w);
                var lo = p == null ? null : Get(p);
                if (p != null && lo != null) ApplyWeapon(p, lo, w);
            }
            catch (Exception ex) { Logger.LogDebug("CS2128Skins: {Msg}", ex.Message); }
        });
    }

    void ApplyWeapon(CCSPlayerController p, Loadout lo, CBasePlayerWeapon w)
    {
        var item = w.AttributeManager.Item;
        int def = item.ItemDefinitionIndex;
        bool knife = IsKnife(w.DesignerName);
        if (knife && lo.Knife != 0)
        {
            if (def != lo.Knife) w.AcceptInput("ChangeSubclass", value: lo.Knife.ToString());
            item.ItemDefinitionIndex = (ushort)lo.Knife;
            item.EntityQuality = 3;
            def = lo.Knife;
        }
        lo.Skins.TryGetValue(def, out var s);
        if (s == null && !(knife && lo.Knife != 0)) return;

        item.AttributeList.Attributes.RemoveAll();
        item.NetworkedDynamicAttributes.Attributes.RemoveAll();
        NewItemId(item);
        item.AccountID = (uint)(p.SteamID & 0xFFFFFFFF);
        if (!knife) item.EntityQuality = 0;
        if (s == null || s.Paint == 0) { w.FallbackPaintKit = 0; return; }

        w.FallbackPaintKit = s.Paint; w.FallbackSeed = s.Seed; w.FallbackWear = s.Wear;
        foreach (var list in new[] { item.NetworkedDynamicAttributes, item.AttributeList })
        {
            SetAttr(list, "set item texture prefab", s.Paint);
            SetAttr(list, "set item texture seed", s.Seed);
            SetAttr(list, "set item texture wear", s.Wear);
        }
        if (!string.IsNullOrEmpty(s.NameTag)) item.CustomName = s.NameTag;
        if (!knife)
            for (int i = 0; i < 5; i++)
            {
                if (s.Stickers[i] == 0) continue;
                SetAttr(item.NetworkedDynamicAttributes, $"sticker slot {i} id", Bits(s.Stickers[i]));
                SetAttr(item.NetworkedDynamicAttributes, $"sticker slot {i} wear", s.StickerWear[i]);
            }
        var legacy = FindSkin(def, s.Paint)?.Legacy ?? false;
        w.AcceptInput("SetBodygroup", value: $"body,{(legacy ? 1 : 0)}");
    }

    HookResult OnPlayerSpawn(EventPlayerSpawn e, GameEventInfo info)
    {
        var p = e.Userid;
        if (p == null || Get(p) == null) return HookResult.Continue;
        AddTimer(0.1f, () => { if (p.IsValid) { ApplyAgent(p); ApplyGloves(p); } }, TimerFlags.STOP_ON_MAPCHANGE);
        return HookResult.Continue;
    }

    void ApplyAgent(CCSPlayerController p)
    {
        var lo = Get(p); var pawn = p.PlayerPawn.Value;
        if (lo == null || pawn is not { IsValid: true } || !p.PawnIsAlive) return;
        var model = p.Team == CsTeam.Terrorist ? lo.AgentT : p.Team == CsTeam.CounterTerrorist ? lo.AgentCT : "";
        if (!string.IsNullOrEmpty(model)) pawn.SetModel(model);
    }

    void ApplyGloves(CCSPlayerController p)
    {
        var lo = Get(p); var pawn = p.PlayerPawn.Value;
        if (lo == null || lo.Gloves == 0 || pawn is not { IsValid: true } || !p.PawnIsAlive) return;
        if (!lo.Skins.TryGetValue(lo.Gloves, out var s) || s.Paint == 0) return;
        var item = pawn.EconGloves;
        item.NetworkedDynamicAttributes.Attributes.RemoveAll();
        item.AttributeList.Attributes.RemoveAll();
        item.ItemDefinitionIndex = (ushort)lo.Gloves;
        NewItemId(item);
        foreach (var list in new[] { item.NetworkedDynamicAttributes, item.AttributeList })
        {
            SetAttr(list, "set item texture prefab", s.Paint);
            SetAttr(list, "set item texture seed", s.Seed);
            SetAttr(list, "set item texture wear", s.Wear);
        }
        item.Initialized = true;
        unchecked { pawn.EconGlovesChanged++; }
        Utilities.SetStateChanged(pawn, "CCSPlayerPawn", "m_nEconGlovesChanged");
        // agent models hide their own hands with this bodygroup (1 = hide default gloves); going through 0 makes the change send
        pawn.AcceptInput("SetBodygroup", value: $"{GloveBodygroup},0");
        AddTimer(0.2f, () => { if (pawn.IsValid) pawn.AcceptInput("SetBodygroup", value: $"{GloveBodygroup},1"); }, TimerFlags.STOP_ON_MAPCHANGE);
    }

    // Gives the player new copies of the matching weapons so the change shows straight away (ammo is kept).
    void Refresh(CCSPlayerController p, Func<int, bool, bool> which)
    {
        var pawn = p.PlayerPawn.Value;
        if (pawn?.WeaponServices == null || !p.PawnIsAlive || p.Team is CsTeam.None or CsTeam.Spectator) return;
        var active = pawn.WeaponServices.ActiveWeapon.Value;
        var redo = new List<(string Cls, int Clip, int Reserve, string Slot)>();
        string? slot = null;
        foreach (var hnd in pawn.WeaponServices.MyWeapons)
        {
            var w = hnd.Value;
            if (w == null || !w.IsValid) continue;
            int def = w.AttributeManager.Item.ItemDefinitionIndex;
            bool knife = IsKnife(w.DesignerName);
            if (!which(def, knife)) continue;
            string cls;
            if (knife) cls = p.Team == CsTeam.Terrorist ? "weapon_knife_t" : "weapon_knife";
            else if (_weapons.TryGetValue(def, out var wd) && wd.Cat != "Gloves") cls = wd.Cls;
            else continue;
            var cat = knife ? "Knives" : _weapons[def].Cat;
            var sl = cat == "Pistols" ? "slot2" : cat is "Knives" or "Equipment" ? "slot3" : "slot1";
            if (active != null && w.Handle == active.Handle) slot = sl;
            redo.Add((cls, w.Clip1, w.ReserveAmmo[0], sl));
            w.AddEntityIOEvent("Kill", w, null, "", 0.05f);
        }
        if (redo.Count == 0) return;
        AddTimer(0.15f, () =>
        {
            if (!p.IsValid || !p.PawnIsAlive) return;
            foreach (var r in redo)
            {
                var nw = p.GiveNamedItem<CBasePlayerWeapon>(r.Cls);
                if (nw == null || IsKnife(r.Cls)) continue;
                var (clip, res) = (r.Clip, r.Reserve);
                Server.NextFrame(() => { if (nw.IsValid) { nw.Clip1 = clip; nw.ReserveAmmo[0] = res; } });
            }
            if (slot != null) p.ExecuteClientCommand(slot);
        }, TimerFlags.STOP_ON_MAPCHANGE);
    }

    void RefreshDef(CCSPlayerController p, int def)
    {
        if (_weapons.TryGetValue(def, out var w) && w.Cat == "Gloves") { ApplyGloves(p); return; }
        if (_weapons.TryGetValue(def, out w) && w.Cat == "Knives") { Refresh(p, (d, k) => k); return; }
        Refresh(p, (d, k) => !k && d == def);
    }

    void RefreshAll(CCSPlayerController p)
    {
        Refresh(p, (d, k) => k || _weapons.ContainsKey(d));
        ApplyGloves(p); ApplyAgent(p);
    }

    // ------------------------------------------------------------------ helpers
    static void Say(CCSPlayerController p, string m) => p.PrintToChat(P + m);

    static ChatMenu NewMenu(string title) => new(title) { PostSelectAction = PostSelectAction.Close };

    string SkinLabel(int def, SkinSel? s)
    {
        if (s == null || s.Paint == 0) return "Default";
        return FindSkin(def, s.Paint)?.Name ?? $"paint {s.Paint}";
    }

    int HeldDef(CCSPlayerController p, out bool knife)
    {
        knife = false;
        var w = p.PlayerPawn.Value?.WeaponServices?.ActiveWeapon.Value;
        if (w == null || !w.IsValid) return 0;
        knife = IsKnife(w.DesignerName);
        var lo = Get(p);
        if (knife) return lo != null && lo.Knife != 0 ? lo.Knife : 0;
        int def = w.AttributeManager.Item.ItemDefinitionIndex;
        return _weapons.ContainsKey(def) ? def : 0;
    }

    SkinSel Sel(Loadout lo, int def) => lo.Skins.TryGetValue(def, out var s) ? s : (lo.Skins[def] = new SkinSel());

    bool Ready(CCSPlayerController? p, out Loadout lo)
    {
        lo = null!;
        if (p == null || !p.IsValid || p.IsBot) return false;
        if (Get(p) == null) LoadPlayer(p);
        lo = Get(p)!;
        return lo != null;
    }

    // ------------------------------------------------------------------ menus
    [ConsoleCommand("css_ws", "Skins menu")]
    [ConsoleCommand("css_skins", "Skins menu")]
    [ConsoleCommand("css_loadout", "Skins menu")]
    public void CmdMain(CCSPlayerController? p, CommandInfo info)
    {
        if (!Ready(p, out _)) return;
        if (info.ArgCount > 1) { SearchHeld(p!, info.ArgString.Trim()); return; }
        var m = NewMenu("Loadout");
        m.AddMenuOption("Weapon skins", (pl, _) => OpenCategories(pl));
        m.AddMenuOption("Knife", (pl, _) => OpenKnives(pl));
        m.AddMenuOption("Gloves", (pl, _) => OpenGloves(pl));
        m.AddMenuOption("Agents", (pl, _) => OpenAgentTeams(pl));
        m.AddMenuOption("Preset sets", (pl, _) => OpenPresets(pl));
        m.AddMenuOption("Stickers (weapon in hand)", (pl, _) => ShowStickers(pl));
        m.AddMenuOption("Reset everything", (pl, _) => ConfirmReset(pl));
        MenuManager.OpenChatMenu(p!, m);
        Say(p!, "Also: \x04!gen\x01, \x04!presets\x01, \x04!knife\x01, \x04!gloves\x01, \x04!agents\x01, \x04!sticker\x01, \x04!nametag\x01, \x04!ws <skin name>\x01");
    }

    void OpenCategories(CCSPlayerController p)
    {
        var m = NewMenu("Weapon skins");
        foreach (var c in Cats)
        {
            var cat = c;
            if (_weapons.Values.Any(w => w.Cat == cat)) m.AddMenuOption(cat == "Equipment" ? "Zeus" : cat, (pl, _) => OpenWeapons(pl, cat));
        }
        MenuManager.OpenChatMenu(p, m);
    }

    void OpenWeapons(CCSPlayerController p, string cat)
    {
        if (!Ready(p, out var lo)) return;
        var m = NewMenu(cat);
        foreach (var w in _weapons.Values.Where(w => w.Cat == cat).OrderBy(w => w.Name))
        {
            var def = w.Def;
            lo.Skins.TryGetValue(def, out var s);
            m.AddMenuOption($"{w.Name} \x08[{SkinLabel(def, s)}]", (pl, _) => OpenSkins(pl, def));
        }
        MenuManager.OpenChatMenu(p, m);
    }

    void OpenSkins(CCSPlayerController p, int def, IEnumerable<Skin>? only = null)
    {
        var name = _weapons.TryGetValue(def, out var w) ? w.Name : def.ToString();
        var m = NewMenu(name);
        m.AddMenuOption(_weapons.TryGetValue(def, out w) && w.Cat == "Knives" ? "Vanilla" : "Default", (pl, _) => PickSkin(pl, def, null));
        foreach (var s in only ?? (_skins.TryGetValue(def, out var l) ? l : new List<Skin>()))
        {
            var sk = s;
            m.AddMenuOption(sk.Name, (pl, _) => PickSkin(pl, def, sk));
        }
        MenuManager.OpenChatMenu(p, m);
    }

    void PickSkin(CCSPlayerController p, int def, Skin? sk)
    {
        if (!Ready(p, out var lo)) return;
        var s = Sel(lo, def);
        if (sk == null) { s.Paint = 0; Save(p); RefreshDef(p, def); Say(p, $"{_weapons[def].Name}: default."); return; }
        s.Paint = sk.Paint; s.Seed = 0; s.Wear = Math.Clamp(0.0001f, sk.Min, sk.Max);
        if (_weapons[def].Cat == "Knives") lo.Knife = def;
        if (_weapons[def].Cat == "Gloves") lo.Gloves = def;
        Save(p); RefreshDef(p, def);
        Say(p, $"{_weapons[def].Name} | {sk.Name} equipped. Pick a wear, or use \x04!gen\x01 for an exact pattern and float.");
        var m = NewMenu("Wear");
        foreach (var x in Wears)
        {
            if (sk.Max <= x.Lo || sk.Min >= x.Hi) continue;
            var wear = Math.Clamp(x.Pick, Math.Max(sk.Min, x.Lo), Math.Min(sk.Max, x.Hi));
            if (wear <= 0) wear = 0.0001f;
            var label = x.Name;
            m.AddMenuOption(label, (pl, _) =>
            {
                if (!Ready(pl, out var l2)) return;
                Sel(l2, def).Wear = wear; Save(pl); RefreshDef(pl, def); Say(pl, $"{label} ({wear:0.####}).");
            });
        }
        MenuManager.OpenChatMenu(p, m);
    }

    [ConsoleCommand("css_knife", "Knife menu")]
    public void CmdKnife(CCSPlayerController? p, CommandInfo info) { if (Ready(p, out _)) OpenKnives(p!); }

    void OpenKnives(CCSPlayerController p)
    {
        if (!Ready(p, out var lo)) return;
        var m = NewMenu("Knife");
        m.AddMenuOption("Default knife" + (lo.Knife == 0 ? " \x04*" : ""), (pl, _) =>
        {
            if (!Ready(pl, out var l2)) return;
            l2.Knife = 0; Save(pl); Refresh(pl, (d, k) => k); Say(pl, "Default knife.");
        });
        foreach (var w in _weapons.Values.Where(w => w.Cat == "Knives").OrderBy(w => w.Name))
        {
            var def = w.Def;
            m.AddMenuOption(w.Name + (lo.Knife == def ? " \x04*" : ""), (pl, _) =>
            {
                if (!Ready(pl, out var l2)) return;
                l2.Knife = def; Save(pl); Refresh(pl, (d, k) => k);
                OpenSkins(pl, def);
            });
        }
        MenuManager.OpenChatMenu(p, m);
    }

    [ConsoleCommand("css_gloves", "Gloves menu")]
    public void CmdGloves(CCSPlayerController? p, CommandInfo info) { if (Ready(p, out _)) OpenGloves(p!); }

    void OpenGloves(CCSPlayerController p)
    {
        if (!Ready(p, out var lo)) return;
        var m = NewMenu("Gloves");
        m.AddMenuOption("Default gloves" + (lo.Gloves == 0 ? " \x04*" : ""), (pl, _) =>
        {
            if (!Ready(pl, out var l2)) return;
            l2.Gloves = 0; Save(pl); Say(pl, "Default gloves from your next spawn.");
        });
        foreach (var w in _weapons.Values.Where(w => w.Cat == "Gloves").OrderBy(w => w.Name))
        {
            var def = w.Def;
            m.AddMenuOption(w.Name + (lo.Gloves == def ? " \x04*" : ""), (pl, _) => OpenSkins(pl, def));
        }
        MenuManager.OpenChatMenu(p, m);
    }

    [ConsoleCommand("css_agents", "Agents menu")]
    [ConsoleCommand("css_agent", "Agents menu")]
    public void CmdAgents(CCSPlayerController? p, CommandInfo info) { if (Ready(p, out _)) OpenAgentTeams(p!); }

    void OpenAgentTeams(CCSPlayerController p)
    {
        var m = NewMenu("Agents");
        m.AddMenuOption("Terrorist", (pl, _) => OpenAgents(pl, "T"));
        m.AddMenuOption("Counter-Terrorist", (pl, _) => OpenAgents(pl, "CT"));
        MenuManager.OpenChatMenu(p, m);
    }

    void OpenAgents(CCSPlayerController p, string team)
    {
        if (!Ready(p, out var lo)) return;
        var cur = team == "T" ? lo.AgentT : lo.AgentCT;
        var m = NewMenu(team == "T" ? "T agents" : "CT agents");
        m.AddMenuOption("Default" + (cur == "" ? " \x04*" : ""), (pl, _) => SetAgent(pl, team, null));
        foreach (var a in _agents.Where(a => a.Team == team))
        {
            var ag = a;
            m.AddMenuOption(ag.Name + (cur == ag.Model ? " \x04*" : ""), (pl, _) => SetAgent(pl, team, ag));
        }
        MenuManager.OpenChatMenu(p, m);
    }

    void SetAgent(CCSPlayerController p, string team, Agent? a)
    {
        if (!Ready(p, out var lo)) return;
        if (team == "T") lo.AgentT = a?.Model ?? ""; else lo.AgentCT = a?.Model ?? "";
        Save(p); ApplyAgent(p);
        Say(p, a == null ? "Default agent from your next spawn." : $"{a.Name} equipped.");
    }

    [ConsoleCommand("css_presets", "Preset loadouts")]
    [ConsoleCommand("css_sets", "Preset loadouts")]
    public void CmdPresets(CCSPlayerController? p, CommandInfo info) { if (Ready(p, out _)) OpenPresets(p!); }

    void OpenPresets(CCSPlayerController p)
    {
        if (_presets.Count == 0) { Say(p, "No preset sets loaded."); return; }
        var m = NewMenu("Preset sets (knife, gloves and every gun)");
        foreach (var pr in _presets)
        {
            var x = pr;
            m.AddMenuOption($"{x.Name} \x08- {x.Description}", (pl, _) => ApplyPreset(pl, x));
        }
        MenuManager.OpenChatMenu(p, m);
    }

    void ApplyPreset(CCSPlayerController p, Preset pr)
    {
        if (!Ready(p, out var lo)) return;
        void Put(int def, int paint, int seed, int[]? st)
        {
            if (def == 0 || paint == 0) return;
            var sk = FindSkin(def, paint);
            var s = new SkinSel { Paint = paint, Seed = seed, Wear = sk == null ? 0.0001f : Math.Clamp(0.0001f, sk.Min, sk.Max) };
            if (lo.Skins.TryGetValue(def, out var old)) s.NameTag = old.NameTag;
            if (st != null) for (int i = 0; i < Math.Min(5, st.Length); i++) s.Stickers[i] = st[i];
            lo.Skins[def] = s;
        }
        if (pr.Knife != 0) { lo.Knife = pr.Knife; Put(pr.Knife, pr.KnifePaint, pr.KnifeSeed, null); }
        if (pr.Glove != 0) { lo.Gloves = pr.Glove; Put(pr.Glove, pr.GlovePaint, pr.GloveSeed, null); }
        foreach (var w in pr.Weapons) Put(w.Def, w.Paint, w.Seed, w.Stickers);
        Save(p); RefreshAll(p);
        Say(p, $"Preset \x04{pr.Name}\x01 equipped.");
    }

    void ConfirmReset(CCSPlayerController p)
    {
        var m = NewMenu("Reset every skin, knife, glove and agent?");
        m.AddMenuOption("Yes, reset", (pl, _) => DoReset(pl));
        m.AddMenuOption("No", (_, _) => { });
        MenuManager.OpenChatMenu(p, m);
    }

    [ConsoleCommand("css_wsreset", "Reset your loadout")]
    public void CmdReset(CCSPlayerController? p, CommandInfo info) { if (Ready(p, out _)) ConfirmReset(p!); }

    void DoReset(CCSPlayerController p)
    {
        if (!Ready(p, out _)) return;
        _lo[p.SteamID] = new Loadout(); Save(p); RefreshAll(p);
        Say(p, "Loadout reset. Gloves and agent go back to default from your next spawn.");
    }

    // !ws <text>: skins for the weapon in hand whose name contains the text
    void SearchHeld(CCSPlayerController p, string text)
    {
        int def = HeldDef(p, out bool knife);
        if (def == 0) { Say(p, knife ? "Pick a knife with \x04!knife\x01 first." : "Hold the weapon you want a skin for."); return; }
        var hits = (_skins.TryGetValue(def, out var l) ? l : new List<Skin>()).Where(s => s.Name.Contains(text, StringComparison.OrdinalIgnoreCase)).ToList();
        if (hits.Count == 0) { Say(p, $"No {_weapons[def].Name} skin matches \"{text}\"."); return; }
        if (hits.Count == 1) { PickSkin(p, def, hits[0]); return; }
        OpenSkins(p, def, hits);
    }

    // ------------------------------------------------------------------ stickers and name tags
    [ConsoleCommand("css_stickers", "Stickers on the weapon in hand")]
    public void CmdStickers(CCSPlayerController? p, CommandInfo info) { if (Ready(p, out _)) ShowStickers(p!); }

    void ShowStickers(CCSPlayerController p)
    {
        if (!Ready(p, out var lo)) return;
        int def = HeldDef(p, out bool knife);
        if (def == 0 || knife || _weapons[def].Cat == "Equipment") { Say(p, "Hold a gun to put stickers on it."); return; }
        lo.Skins.TryGetValue(def, out var s);
        Say(p, $"Stickers on your {_weapons[def].Name}:");
        for (int i = 0; i < 5; i++)
        {
            var id = s?.Stickers[i] ?? 0;
            p.PrintToChat($"  {i + 1}: " + (id == 0 ? "empty" : _stickerName.GetValueOrDefault(id, "#" + id)));
        }
        Say(p, "\x04!sticker <slot 1-5> <name or id>\x01 to add, \x04!sticker <slot> 0\x01 to clear. Example: !sticker 1 crown foil");
    }

    [ConsoleCommand("css_sticker", "Put a sticker on the weapon in hand")]
    public void CmdSticker(CCSPlayerController? p, CommandInfo info)
    {
        if (!Ready(p, out _)) return;
        if (info.ArgCount < 3 || !int.TryParse(info.GetArg(1), out var slot) || slot < 1 || slot > 5) { ShowStickers(p!); return; }
        int def = HeldDef(p!, out bool knife);
        if (def == 0 || knife || _weapons[def].Cat == "Equipment") { Say(p!, "Hold a gun to put stickers on it."); return; }
        var text = string.Join(' ', Enumerable.Range(2, info.ArgCount - 2).Select(info.GetArg)).Trim();
        if (int.TryParse(text, out var id))
        {
            if (id != 0 && !_stickerName.ContainsKey(id)) { Say(p!, $"No sticker with id {id}."); return; }
            SetSticker(p!, def, slot - 1, id);
            return;
        }
        var hits = _stickers.Where(s => s.Name.Contains(text, StringComparison.OrdinalIgnoreCase)).OrderBy(s => s.Name).Take(60).ToList();
        if (hits.Count == 0) { Say(p!, $"No sticker matches \"{text}\"."); return; }
        if (hits.Count == 1) { SetSticker(p!, def, slot - 1, hits[0].Id); return; }
        var m = NewMenu($"Sticker slot {slot}" + (hits.Count == 60 ? " (first 60 - type more of the name)" : ""));
        foreach (var h in hits) { var hid = h.Id; m.AddMenuOption(h.Name, (pl, _) => SetSticker(pl, def, slot - 1, hid)); }
        MenuManager.OpenChatMenu(p!, m);
    }

    void SetSticker(CCSPlayerController p, int def, int slot, int id)
    {
        if (!Ready(p, out var lo)) return;
        var s = Sel(lo, def);
        s.Stickers[slot] = id; s.StickerWear[slot] = 0;
        Save(p); RefreshDef(p, def);
        Say(p, id == 0 ? $"Slot {slot + 1} cleared." : $"Slot {slot + 1}: {_stickerName[id]}" + (s.Paint == 0 ? " (stickers show on a skinned weapon - pick a skin too)" : ""));
    }

    [ConsoleCommand("css_nametag", "Name tag on the weapon in hand")]
    public void CmdNameTag(CCSPlayerController? p, CommandInfo info)
    {
        if (!Ready(p, out var lo)) return;
        int def = HeldDef(p!, out bool knife);
        if (def == 0) { Say(p!, knife ? "Pick a knife with \x04!knife\x01 first." : "Hold the weapon you want to name."); return; }
        var text = info.ArgString.Trim().Trim('"');
        if (text.Length > 20) text = text[..20];
        Sel(lo, def).NameTag = text; Save(p!); RefreshDef(p!, def);
        Say(p!, text == "" ? "Name tag removed." : $"Name tag: \"{text}\"");
    }

    // ------------------------------------------------------------------ !gen (same order as the CS:GO pack)
    // !gen <weapon> <skin> [pattern] [wear] [sticker id] [sticker wear] ... (up to 5 stickers)
    // weapon: item definition index or name (ak47, weapon_ak47, karambit, sport_gloves ...); skin: paint index
    [ConsoleCommand("css_gen", "Gen code: !gen <weapon> <skin> [pattern] [wear] [sticker wear ...]")]
    public void CmdGen(CCSPlayerController? p, CommandInfo info)
    {
        if (!Ready(p, out var lo)) return;
        if (info.ArgCount < 3)
        {
            Say(p!, "Usage: \x04!gen <weapon> <skin id> [pattern 0-1000] [wear 0-1] [sticker id] [sticker wear] ...");
            int held = HeldDef(p!, out _);
            if (held != 0 && lo.Skins.TryGetValue(held, out var cur) && cur.Paint != 0)
            {
                var st = string.Join("", Enumerable.Range(0, 5).Reverse().SkipWhile(i => cur.Stickers[i] == 0).Reverse().Select(i => $" {cur.Stickers[i]} {cur.StickerWear[i]:0.##}"));
                Say(p!, $"Your {_weapons[held].Name}: !gen {held} {cur.Paint} {cur.Seed} {cur.Wear:0.######}{st}");
            }
            return;
        }
        var w = FindWeapon(info.GetArg(1));
        if (w == null) { Say(p!, $"Unknown weapon \"{info.GetArg(1)}\"."); return; }
        if (!int.TryParse(info.GetArg(2), out var paint) || paint < 0) { Say(p!, "The skin id is a number (paint index)."); return; }
        int seed = 0; float wear = 0.0001f;
        if (info.ArgCount > 3 && (!int.TryParse(info.GetArg(3), out seed) || seed < 0 || seed > 1000)) seed = 0;
        if (info.ArgCount > 4 && (!float.TryParse(info.GetArg(4), System.Globalization.NumberStyles.Float, System.Globalization.CultureInfo.InvariantCulture, out wear) || wear <= 0 || wear > 1)) wear = 0.0001f;

        var s = Sel(lo, w.Def);
        s.Paint = paint; s.Seed = seed; s.Wear = wear;
        if (w.Cat == "Knives") lo.Knife = w.Def;
        else if (w.Cat == "Gloves") lo.Gloves = w.Def;
        else if (info.ArgCount > 5)
        {
            for (int i = 0; i < 5; i++)
            {
                int a = 5 + i * 2;
                if (info.ArgCount <= a) break;
                s.Stickers[i] = int.TryParse(info.GetArg(a), out var sid) && (sid == 0 || _stickerName.ContainsKey(sid)) ? sid : 0;
                s.StickerWear[i] = info.ArgCount > a + 1 && float.TryParse(info.GetArg(a + 1), System.Globalization.NumberStyles.Float, System.Globalization.CultureInfo.InvariantCulture, out var sw) ? Math.Clamp(sw, 0, 1) : 0;
            }
        }
        Save(p!); RefreshDef(p!, w.Def);
        var known = FindSkin(w.Def, paint);
        Say(p!, $"{w.Name} | {(paint == 0 ? "Default" : known?.Name ?? $"paint {paint} (not listed for this weapon)")} - pattern {seed}, wear {wear:0.######}.");
    }

    Weapon? FindWeapon(string a)
    {
        if (int.TryParse(a, out var d)) return _weapons.GetValueOrDefault(d);
        a = a.ToLowerInvariant();
        string Norm(string x) => x.ToLowerInvariant().Replace("weapon_", "").Replace("knife_", "").Replace("-", "").Replace(" ", "").Replace("_", "");
        var n = Norm(a);
        return _weapons.Values.FirstOrDefault(w => w.Cls.Equals(a, StringComparison.OrdinalIgnoreCase) || w.Cls.Equals("weapon_" + a, StringComparison.OrdinalIgnoreCase))
            ?? _weapons.Values.FirstOrDefault(w => Norm(w.Cls) == n || Norm(w.Name) == n)
            ?? _weapons.Values.FirstOrDefault(w => Norm(w.Name).StartsWith(n));
    }
}

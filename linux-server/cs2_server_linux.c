/*
 * cs2-server - CS2 dedicated server tool for Linux (headless counterpart of the
 * Windows CS2 Server Launcher): SteamCMD install/update, 64/128/256 tick patch,
 * MatchZy / Retakes + InstaDefuse / Deathmatch / 1v1 Arenas modes, RCON, players, admins, matches.
 *
 * LAN / -insecure servers only. Never touches official Valve servers.
 *
 * Build: ../build.sh linux (generates cs2server_sh.h from cs2server.sh).
 */
#define _GNU_SOURCE
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <strings.h>
#include <ctype.h>
#include <ftw.h>
#include <stdarg.h>
#include <errno.h>
#include <signal.h>
#include <time.h>
#include <unistd.h>
#include <fcntl.h>
#include <poll.h>
#include <dirent.h>
#include <ifaddrs.h>
#include <sys/wait.h>
#include <sys/stat.h>
#include <sys/socket.h>
#include <sys/random.h>
#include <netinet/in.h>
#include <arpa/inet.h>
#include "../engine/tp_files_posix.h"
#include "cs2server_sh.h"            /* cs2server_sh[], cs2server_sh_len (xxd -i cs2server.sh) */

#define APP_VER "1.0"
#define PATHN 4096

#define NMODES 6
#define MODE_RETAKES 3
#define MODE_DM 4
#define MODE_ARENAS 5
static const char *MODES[NMODES] = { "competitive", "wingman", "practice", "retakes", "deathmatch", "arenas" };

typedef struct {
    char root[PATHN], steamcmd[PATHN];
    int tick, mode, port, maxpl, lan, noplug, skins;
    char map[128], name[128], pass[128], rcon[128], gslt[128];
} Cfg;

/* ------------------------------------------------------------ output */
static FILE *g_logf = NULL;
static void Log(const char *fmt, ...)
{
    char b[8192]; va_list a; va_start(a, fmt); vsnprintf(b, sizeof b, fmt, a); va_end(a);
    time_t t = time(NULL); struct tm tm; localtime_r(&t, &tm);
    printf("[%02d:%02d:%02d] %s\n", tm.tm_hour, tm.tm_min, tm.tm_sec, b); fflush(stdout);
    if (g_logf) { fprintf(g_logf, "[%04d-%02d-%02d %02d:%02d:%02d] %s\n", tm.tm_year + 1900, tm.tm_mon + 1, tm.tm_mday, tm.tm_hour, tm.tm_min, tm.tm_sec, b); fflush(g_logf); }
}
static void Die(const char *fmt, ...)
{
    char b[4096]; va_list a; va_start(a, fmt); vsnprintf(b, sizeof b, fmt, a); va_end(a);
    fprintf(stderr, "ERROR: %s\n", b); exit(1);
}

/* ------------------------------------------------------------ paths */
static void XdgDir(const char *env, const char *fallback, const char *sub, char *out)
{
    const char *x = getenv(env), *h = getenv("HOME");
    if (x && *x) snprintf(out, PATHN, "%s/cs2-128-tick%s", x, sub);
    else snprintf(out, PATHN, "%s/%s/cs2-128-tick%s", h && *h ? h : ".", fallback, sub);
}
static char g_cfgPath[PATHN] = "";
static void StatePath(char *o) { char d[PATHN]; XdgDir("XDG_STATE_HOME", ".local/state", "", d); tpl_mkdirs(d); snprintf(o, PATHN, "%s/server.run", d); }
static void LogDir(char *o) { XdgDir("XDG_STATE_HOME", ".local/state", "/logs", o); tpl_mkdirs(o); }
static void BansPath(char *o) { char d[PATHN]; XdgDir("XDG_DATA_HOME", ".local/share", "", d); tpl_mkdirs(d); snprintf(o, PATHN, "%s/bans.txt", d); }

static int IsDir(const char *p) { struct stat s; return stat(p, &s) == 0 && S_ISDIR(s.st_mode); }

/* ------------------------------------------------------------ config */
static void CfgDefaults(Cfg *c)
{
    memset(c, 0, sizeof *c);
    const char *h = getenv("HOME"); if (!h || !*h) h = ".";
    snprintf(c->root, PATHN, "%s/cs2-server", h);
    snprintf(c->steamcmd, PATHN, "%s/steamcmd", h);
    c->tick = 128; c->mode = 0; c->port = 27015; c->maxpl = 10; c->lan = 1; c->skins = 1;
    strcpy(c->map, "de_dust2"); strcpy(c->name, "CS2 LAN server");
}
static int ModeIndex(const char *s) { for (int i = 0; i < NMODES; i++) if (!strcasecmp(s, MODES[i])) return i; return -1; }

static int CfgSet(Cfg *c, const char *k, const char *v)
{
#define S(f) snprintf(c->f, sizeof c->f, "%s", v)
    if (!strcmp(k, "root")) S(root);
    else if (!strcmp(k, "steamcmd")) S(steamcmd);
    else if (!strcmp(k, "tick")) { int t = atoi(v); if (t != 64 && t != 128 && t != 256) return 0; c->tick = t; }
    else if (!strcmp(k, "mode")) { int m = ModeIndex(v); if (m < 0) return 0; c->mode = m; }
    else if (!strcmp(k, "port")) { int p = atoi(v); if (p < 1 || p > 65535) return 0; c->port = p; }
    else if (!strcmp(k, "maxplayers")) { int p = atoi(v); if (p < 1 || p > 64) return 0; c->maxpl = p; }
    else if (!strcmp(k, "lan")) c->lan = atoi(v) != 0 || !strcmp(v, "yes") || !strcmp(v, "true");
    else if (!strcmp(k, "noplugins")) c->noplug = atoi(v) != 0 || !strcmp(v, "yes") || !strcmp(v, "true");
    else if (!strcmp(k, "skins")) c->skins = atoi(v) != 0 || !strcmp(v, "yes") || !strcmp(v, "true") || !strcmp(v, "on");
    else if (!strcmp(k, "map")) S(map);
    else if (!strcmp(k, "name")) S(name);
    else if (!strcmp(k, "password")) S(pass);
    else if (!strcmp(k, "rcon")) S(rcon);
    else if (!strcmp(k, "gslt")) S(gslt);
    else return 0;
    return 1;
#undef S
}
static void CfgLoad(Cfg *c)
{
    CfgDefaults(c);
    FILE *f = fopen(g_cfgPath, "r"); if (!f) return;
    char ln[PATHN + 64];
    while (fgets(ln, sizeof ln, f)) {
        ln[strcspn(ln, "\r\n")] = 0;
        if (!ln[0] || ln[0] == '#') continue;
        char *e = strchr(ln, '='); if (!e) continue; *e = 0;
        if (!CfgSet(c, ln, e + 1)) fprintf(stderr, "warning: %s: ignoring '%s'\n", g_cfgPath, ln);
    }
    fclose(f);
}
static void CfgSave(const Cfg *c)
{
    char d[PATHN]; snprintf(d, sizeof d, "%s", g_cfgPath); char *s = strrchr(d, '/'); if (s) { *s = 0; tpl_mkdirs(d); }
    char t[PATHN + 8]; snprintf(t, sizeof t, "%s.tmp", g_cfgPath);
    int fd = open(t, O_WRONLY | O_CREAT | O_TRUNC, 0600); if (fd < 0) Die("cannot write %s: %s", t, strerror(errno));
    FILE *f = fdopen(fd, "w");
    fprintf(f, "# cs2-server settings (contains passwords / GSLT - keep private, never commit)\n");
    fprintf(f, "root=%s\nsteamcmd=%s\ntick=%d\nmode=%s\nmap=%s\nport=%d\nmaxplayers=%d\nname=%s\nlan=%d\nnoplugins=%d\nskins=%d\npassword=%s\nrcon=%s\ngslt=%s\n",
            c->root, c->steamcmd, c->tick, MODES[c->mode], c->map, c->port, c->maxpl, c->name, c->lan, c->noplug, c->skins, c->pass, c->rcon, c->gslt);
    fclose(f);
    if (rename(t, g_cfgPath)) Die("cannot write %s: %s", g_cfgPath, strerror(errno));
}

/* ------------------------------------------------------------ helper script */
static char g_helper[PATHN] = "";
static void HelperPath(void)
{
    if (g_helper[0]) return;
    char d[PATHN]; XdgDir("XDG_CACHE_HOME", ".cache", "", d); tpl_mkdirs(d);
    snprintf(g_helper, PATHN, "%s/cs2server-%s.sh", d, APP_VER);
    if (!tpl_write_file(g_helper, cs2server_sh, cs2server_sh_len, 0700, NULL)) Die("cannot write %s", g_helper);
}
/* run "sh helper action args..." with output passed through; returns exit code */
static int RunHelper(const char *action, const char *a1, const char *a2)
{
    HelperPath();
    pid_t p = fork();
    if (p < 0) return -1;
    if (p == 0) {
        if (g_logf) { /* tee-less: helper writes to our stdout; the log gets a summary from the caller */ }
        execlp("sh", "sh", g_helper, action, a1 ? a1 : "", a2 ? a2 : "", (char *)NULL);
        _exit(127);
    }
    int st = 0; while (waitpid(p, &st, 0) < 0 && errno == EINTR) {}
    return WIFEXITED(st) ? WEXITSTATUS(st) : 128;
}
/* same, but capture stdout */
static char *RunHelperCapture(const char *action, const char *a1, int *rc)
{
    HelperPath();
    int fd[2]; if (pipe(fd)) { *rc = -1; return NULL; }
    pid_t p = fork();
    if (p < 0) { *rc = -1; return NULL; }
    if (p == 0) { dup2(fd[1], 1); close(fd[0]); close(fd[1]); execlp("sh", "sh", g_helper, action, a1 ? a1 : "", (char *)NULL); _exit(127); }
    close(fd[1]);
    size_t cap = 4096, n = 0; char *b = malloc(cap); ssize_t r;
    while ((r = read(fd[0], b + n, cap - n - 1)) > 0) { n += (size_t)r; if (n + 1 >= cap) b = realloc(b, cap *= 2); }
    close(fd[0]); b[n] = 0;
    int st = 0; while (waitpid(p, &st, 0) < 0 && errno == EINTR) {}
    *rc = WIFEXITED(st) ? WEXITSTATUS(st) : 128;
    return b;
}

/* ------------------------------------------------------------ server folder */
static void CsPath(const Cfg *c, const char *rel, char *o) { snprintf(o, PATHN, "%s/%s", c->root, rel); }
static int HasServer(const Cfg *c) { char p[PATHN]; CsPath(c, "game/bin/linuxsteamrt64/cs2", p); return tpl_exists(p) && tpl_is_cs2(c->root); }
static int HasCss(const Cfg *c) { char p[PATHN]; CsPath(c, "game/csgo/addons/counterstrikesharp", p); return IsDir(p); }

/* a map given as a number is a Steam Workshop ID (loaded with +host_workshop_map) */
static int IsWorkshopId(const char *m)
{
    if (!m || !m[0]) return 0;
    for (const char *q = m; *q; q++) if (*q < '0' || *q > '9') return 0;
    return 1;
}

static void WriteModeCfg(const Cfg *c)
{
    char p[PATHN]; snprintf(p, PATHN, "%s/game/csgo/cfg/cs2launcher_%s.cfg", c->root, MODES[c->mode]);
    const char *body; char buf[2048];
    switch (c->mode) {
    case 0: body = "// CS2 128-Tick - competitive (MatchZy)\nmatchzy_autostart_mode 1\nmp_autokick 0\nsv_allow_votes 0\n"; break;
    case 1: body = "// CS2 128-Tick - wingman (MatchZy)\nmatchzy_autostart_mode 1\nmp_autokick 0\nsv_allow_votes 0\n"; break;
    case 2: body = "// CS2 128-Tick - practice (MatchZy practice mode; players can also type .prac)\nmatchzy_autostart_mode 2\nmp_autokick 0\n"; break;
    case MODE_RETAKES: body = "// CS2 128-Tick - retakes (RetakesPlugin + InstaDefuse; bomb is auto-planted by Retakes)\n"
                    "mp_autokick 0\nsv_allow_votes 0\nbot_quota 0\nbot_kick\n"; break;
    case MODE_DM:
        /* expert bots fill every free slot; a joining player takes a bot's place */
        snprintf(buf, sizeof buf, "// CS2 128-Tick - deathmatch (CS2-Deathmatch plugin + expert bots)\n"
                 "mp_autokick 0\nsv_allow_votes 0\nmp_autoteambalance 0\nmp_limitteams 0\n"
                 "bot_difficulty 3\nbot_chatter off\nbot_join_after_player 0\nbot_quota_mode fill\nbot_kick\nbot_quota %d\n"
                 "mp_ct_default_primary weapon_ak47\nmp_t_default_primary weapon_ak47\nmp_ct_default_secondary weapon_deagle\nmp_t_default_secondary weapon_deagle\n"
                 "mp_death_drop_healthshot 0\nammo_item_limit_healthshot 0\nmp_items_prohibited 57\nmp_weapons_allow_zeus 0\n"
                 "mp_buy_anywhere 0\nmp_buytime 0\nmp_warmuptime 0\nmp_warmup_end\n",
                 c->maxpl > 1 ? c->maxpl : 10);
        body = buf; break;
    default:
        /* K4-Arenas writes its own game settings (cfg/K4-Arenas/gameconfig.cfg); its bots add-on puts a bot into an arena without an opponent */
        body = "// CS2 128-Tick - 1v1 arenas (K4-Arenas + bots add-on; AK-47 + Desert Eagle rounds)\nmp_autokick 0\nsv_allow_votes 0\nbot_difficulty 3\nbot_chatter off\n"
               "mp_warmuptime 0\nmp_warmup_end\n"; break;
    }
    FILE *f = fopen(p, "wb"); if (f) { fputs(body, f); fclose(f); } else Log("WARNING: cannot write %s (%s)", p, strerror(errno));
}

/* Deathmatch and 1v1 Arenas: AK-47 + Desert Eagle only. The plugins read these files at load; settings left out keep
   the plugin's defaults. Written on every start in those modes; a config that was there before is kept once as *.before-launcher */
static const char DM_WEAPONS_JSON[] =
"{\n"
"  \"Gameplay Settings\": {\n"
"    \"Custom Modes\": true,\n"
"    \"Random Selection Of Modes\": false,\n"
"    \"Map Start Custom Mode\": 0,\n"
"    \"Allow Buymenu\": false\n"
"  },\n"
"  \"General Settings\": {\n"
"    \"Hide New Mode Countdown\": true\n"
"  },\n"
"  \"Weapons Restrict\": {\n"
"    \"Weapons\": {}\n"
"  },\n"
"  \"Custom Modes\": {\n"
"    \"0\": {\n"
"      \"Name\": \"AK-47 + Desert Eagle\",\n"
"      \"Interval\": 86400,\n"
"      \"Armor\": 2,\n"
"      \"OnlyHS\": false,\n"
"      \"KnifeDamage\": true,\n"
"      \"RandomWeapons\": false,\n"
"      \"CenterMessageText\": \"\",\n"
"      \"PrimaryWeapons\": [ \"weapon_ak47\" ],\n"
"      \"SecondaryWeapons\": [ \"weapon_deagle\" ],\n"
"      \"Utilities\": [],\n"
"      \"ExecuteCommands\": []\n"
"    }\n"
"  },\n"
"  \"ConfigVersion\": 1\n"
"}\n";
static const char K4_WEAPONS_JSON[] =
"{\n"
"  \"round-settings\": [\n"
"    {\n"
"      \"TranslationName\": \"k4.rounds.rifle\",\n"
"      \"TeamSize\": 1,\n"
"      \"PrimaryWeapon\": \"weapon_ak47\",\n"
"      \"SecondaryWeapon\": \"weapon_deagle\",\n"
"      \"UsePreferredPrimary\": false,\n"
"      \"UsePreferredSecondary\": false,\n"
"      \"Armor\": true,\n"
"      \"Helmet\": true,\n"
"      \"EnabledByDefault\": true\n"
"    }\n"
"  ],\n"
"  \"ConfigVersion\": 10\n"
"}\n";
/* Deathmatch: the CS2-Deathmatch plugin runs cfg/deathmatch/deathmatch.cfg on every map. Its own default turns sv_cheats on,
   allows the Zeus and turns infinite ammo off, so the launcher writes this one instead (the old file is kept once as *.before-launcher). */
static const char DM_GAME_CFG[] =
"// Written by the CS2 128-Tick Server Launcher on every Deathmatch start.\n"
"// AK-47 + Desert Eagle only, no healthshots, no Zeus, no grenades. Infinite ammo comes from the CS2128Vote plugin.\n"
"mp_timelimit 30\nmp_maxrounds 0\nsv_disable_radar 1\nsv_alltalk 1\nmp_warmuptime 0\nmp_freezetime 1\n"
"mp_death_drop_grenade 0\nmp_death_drop_gun 0\nmp_drop_grenade_enable 0\nmp_death_drop_c4 0\nmp_death_drop_taser 0\n"
"mp_defuser_allocation 0\nmp_solid_teammates 1\nmp_give_player_c4 0\nmp_playercashawards 0\nmp_teamcashawards 0\n"
"cash_team_bonus_shorthanded 0\nmp_autokick 0\nmp_match_restart_delay 10\nmp_weapons_allow_zeus 0\n"
"// no healthshots: none dropped, none carried, none given\n"
"mp_death_drop_healthshot 0\nammo_item_limit_healthshot 0\nmp_items_prohibited 57\n"
"mp_t_default_grenades \"\"\nmp_ct_default_grenades \"\"\n"
"// needed by the Deathmatch plugin\n"
"mp_max_armor 0\nmp_weapons_allow_typecount -1\nmp_hostages_max 0\nmp_buy_allow_grenades 0\n";
static void WritePluginCfg(const Cfg *c)
{
    if (c->mode == MODE_DM) {
        char dd[PATHN], dp[PATHN + 32], db[PATHN + 64]; struct stat ds;
        snprintf(dd, sizeof dd, "%s/game/csgo/cfg/deathmatch", c->root); mkdir(dd, 0755);
        snprintf(dp, sizeof dp, "%s/deathmatch.cfg", dd); snprintf(db, sizeof db, "%s.before-launcher", dp);
        if (stat(dp, &ds) == 0 && stat(db, &ds) != 0) rename(dp, db);
        FILE *g = fopen(dp, "wb");
        if (g) { fputs(DM_GAME_CFG, g); fclose(g); Log("Deathmatch: no healthshots, no Zeus (cfg/deathmatch/deathmatch.cfg)."); }
        else Log("WARNING: cannot write %s (%s)", dp, strerror(errno));
    }
    const char *dir, *name, *body;
    if (c->mode == MODE_DM) { dir = "Deathmatch"; name = "Deathmatch.json"; body = DM_WEAPONS_JSON; }
    else if (c->mode == MODE_ARENAS) { dir = "K4-Arenas"; name = "K4-Arenas.json"; body = K4_WEAPONS_JSON; }
    else return;
    char d[PATHN], p[PATHN + 64], bak[PATHN + 96];
    snprintf(d, sizeof d, "%s/game/csgo/addons/counterstrikesharp/configs/plugins/%s", c->root, dir);
    snprintf(p, sizeof p, "%s/%s", d, name); snprintf(bak, sizeof bak, "%s.before-launcher", p);
    char cmd[PATHN + 32];
    snprintf(cmd, sizeof cmd, "%s/game/csgo/addons/counterstrikesharp/configs", c->root); mkdir(cmd, 0755);
    snprintf(cmd, sizeof cmd, "%s/game/csgo/addons/counterstrikesharp/configs/plugins", c->root); mkdir(cmd, 0755);
    mkdir(d, 0755);
    struct stat st;
    if (stat(p, &st) == 0 && stat(bak, &st) != 0) {
        FILE *in = fopen(p, "rb"), *out = in ? fopen(bak, "wb") : NULL; char b[4096]; size_t n;
        if (in && out) while ((n = fread(b, 1, sizeof b, in)) > 0) fwrite(b, 1, n, out);
        if (in) fclose(in);
        if (out) fclose(out);
    }
    FILE *f = fopen(p, "wb");
    if (f) { fputs(body, f); fclose(f); Log("Weapons: AK-47 + Desert Eagle only (%s).", name); }
    else Log("WARNING: cannot write %s (%s) - the plugin keeps its own weapon settings.", p, strerror(errno));
}

/* ------------------------------------------------------------ run state (for stop / rcon from another shell) */
typedef struct { pid_t launcher, server; int port; char rcon[128], root[PATHN]; int tick; } RunState;
static int StateRead(RunState *s)
{
    memset(s, 0, sizeof *s);
    char p[PATHN]; StatePath(p);
    FILE *f = fopen(p, "r"); if (!f) return 0;
    char ln[PATHN + 32];
    while (fgets(ln, sizeof ln, f)) {
        ln[strcspn(ln, "\r\n")] = 0;
        if (!strncmp(ln, "launcher=", 9)) s->launcher = (pid_t)atol(ln + 9);
        else if (!strncmp(ln, "server=", 7)) s->server = (pid_t)atol(ln + 7);
        else if (!strncmp(ln, "port=", 5)) s->port = atoi(ln + 5);
        else if (!strncmp(ln, "tick=", 5)) s->tick = atoi(ln + 5);
        else if (!strncmp(ln, "rcon=", 5)) snprintf(s->rcon, sizeof s->rcon, "%s", ln + 5);
        else if (!strncmp(ln, "root=", 5)) snprintf(s->root, sizeof s->root, "%s", ln + 5);
    }
    fclose(f);
    return s->launcher > 0 && kill(s->launcher, 0) == 0;
}
static void StateWrite(const RunState *s)
{
    char p[PATHN]; StatePath(p);
    int fd = open(p, O_WRONLY | O_CREAT | O_TRUNC, 0600); if (fd < 0) return;
    FILE *f = fdopen(fd, "w");
    fprintf(f, "launcher=%ld\nserver=%ld\nport=%d\ntick=%d\nrcon=%s\nroot=%s\n", (long)s->launcher, (long)s->server, s->port, s->tick, s->rcon, s->root);
    fclose(f);
}
static void StateClear(void) { char p[PATHN]; StatePath(p); unlink(p); }

/* ------------------------------------------------------------ RCON (Source RCON over TCP, localhost) */
static int g_rs = -1, g_rid = 10;
static int WaitIn(int s, int ms) { struct pollfd p = { s, POLLIN, 0 }; return poll(&p, 1, ms) > 0; }
static int RecvAll(int s, char *b, int n) { while (n > 0) { if (!WaitIn(s, 3000)) return 0; ssize_t r = recv(s, b, (size_t)n, 0); if (r <= 0) return 0; b += r; n -= (int)r; } return 1; }
static int RconSend(int s, int id, int type, const char *body)
{
    int L = (int)strlen(body), size = 10 + L; char *p = malloc((size_t)size + 4); if (!p) return 0;
    memcpy(p, &size, 4); memcpy(p + 4, &id, 4); memcpy(p + 8, &type, 4); memcpy(p + 12, body, (size_t)L); p[12 + L] = 0; p[13 + L] = 0;
    int ok = send(s, p, (size_t)size + 4, MSG_NOSIGNAL) == size + 4; free(p); return ok;
}
static int RconRecv(int s, int *id, int *type, char **body)
{
    int size; if (!RecvAll(s, (char *)&size, 4)) return -1;
    if (size < 10 || size > (1 << 22)) return -1;
    char *p = malloc((size_t)size + 1); if (!p || !RecvAll(s, p, size)) { free(p); return -1; }
    p[size] = 0; memcpy(id, p, 4); memcpy(type, p + 4, 4); *body = strdup(p + 8); free(p); return 0;
}
static int RconConnect(int port, const char *pw, int quiet)
{
    int s = socket(AF_INET, SOCK_STREAM, 0); if (s < 0) return 0;
    struct sockaddr_in a; memset(&a, 0, sizeof a); a.sin_family = AF_INET; a.sin_port = htons((uint16_t)port); a.sin_addr.s_addr = htonl(INADDR_LOOPBACK);
    if (connect(s, (struct sockaddr *)&a, sizeof a)) { close(s); if (!quiet) fprintf(stderr, "RCON: cannot connect to 127.0.0.1:%d (%s)\n", port, strerror(errno)); return 0; }
    RconSend(s, 1, 3, pw);
    for (int i = 0; i < 4; i++) {
        int id, type; char *b;
        if (!WaitIn(s, 3000) || RconRecv(s, &id, &type, &b)) break;
        free(b);
        if (type == 2) {
            if (id == -1) { close(s); if (!quiet) fprintf(stderr, "RCON: the server rejected the password.\n"); return 0; }
            g_rs = s; return 1;
        }
    }
    close(s); if (!quiet) fprintf(stderr, "RCON: no answer from the server.\n"); return 0;
}
static char *RconExec(const char *cmd)
{
    if (g_rs < 0) return NULL;
    int id = ++g_rid, end = ++g_rid;
    if (!RconSend(g_rs, id, 2, cmd) || !RconSend(g_rs, end, 0, "")) return NULL;
    size_t cap = 8192, len = 0; char *buf = calloc(cap, 1); int any = 0;
    time_t t0 = time(NULL);
    for (;;) {
        if (!WaitIn(g_rs, any ? 400 : 3000)) break;
        int rid, type; char *b;
        if (RconRecv(g_rs, &rid, &type, &b)) break;
        any = 1;
        if (rid == end) { free(b); break; }
        if (rid == id || rid == 0) { size_t L = strlen(b); if (len + L + 1 > cap) { cap = (len + L + 1) * 2; buf = realloc(buf, cap); } memcpy(buf + len, b, L); len += L; buf[len] = 0; }
        free(b);
        if (time(NULL) - t0 > 8) break;
    }
    return buf;
}
/* connect using the running instance's state (or the config) */
static void RconOpen(const Cfg *c, int quiet)
{
    RunState s; int port = c->port; const char *pw = c->rcon;
    if (StateRead(&s)) { port = s.port; pw = s.rcon; }
    else if (!quiet) fprintf(stderr, "note: no running server started by cs2-server was found; trying 127.0.0.1:%d\n", port);
    if (!pw[0]) Die("no RCON password known - start the server with cs2-server start");
    if (!RconConnect(port, pw, quiet)) exit(1);
}

/* ------------------------------------------------------------ steam ids */
static int ToSteam64(const char *in, char out[24])
{
    unsigned long long v; unsigned y, z;
    const char *p = strstr(in, "/profiles/"); if (p) in = p + 10;
    if (!strncmp(in, "7656", 4) && strlen(in) >= 17) { memcpy(out, in, 17); out[17] = 0; for (int i = 0; i < 17; i++) if (out[i] < '0' || out[i] > '9') return 0; return 1; }
    if (sscanf(in, "STEAM_%*u:%u:%u", &y, &z) == 2) { snprintf(out, 24, "%llu", 76561197960265728ULL + (unsigned long long)z * 2 + y); return 1; }
    if (sscanf(in, "[U:1:%llu]", &v) == 1 || sscanf(in, "U:1:%llu", &v) == 1) { snprintf(out, 24, "%llu", 76561197960265728ULL + v); return 1; }
    return 0;
}
/* SteamID64 + name; custom URL names need steamcommunity.com (via the helper/curl) */
static int ResolveProfile(const char *in, char sid[24], char *name, size_t nn)
{
    int rc; char *o = RunHelperCapture("resolve", in, &rc);
    if (o && rc == 0) {
        char *sp = strchr(o, ' '); if (sp) { *sp = 0; snprintf(name, nn, "%s", sp + 1); name[strcspn(name, "\r\n")] = 0; }
        if (ToSteam64(o, sid)) { free(o); return 1; }
    }
    free(o);
    if (ToSteam64(in, sid)) { snprintf(name, nn, "%s", sid); return 1; }    /* offline: keep the id as the name */
    return 0;
}

/* ------------------------------------------------------------ admins */
typedef struct { char name[96], sid[24], flags[512]; int mz; } Admin;
static Admin g_adm[256]; static int g_nadm = 0;

static const char *JStr(const char *p, char *out, size_t n)    /* p at the opening quote; returns after the closing quote */
{
    size_t k = 0; p++;
    while (*p && *p != '"') { if (*p == '\\' && p[1]) p++; if (k + 1 < n) out[k++] = *p; p++; }
    out[k] = 0; return *p ? p + 1 : p;
}
static void AdminsPaths(const Cfg *c, char *css, char *mz)
{
    snprintf(css, PATHN, "%s/game/csgo/addons/counterstrikesharp/configs/admins.json", c->root);
    snprintf(mz, PATHN, "%s/game/csgo/cfg/MatchZy/admins.json", c->root);
}
static void AdminsLoad(const Cfg *c)
{
    g_nadm = 0;
    char cp[PATHN], mp[PATHN]; AdminsPaths(c, cp, mp);
    size_t n; uint8_t *b = tpl_read(cp, &n, NULL);
    if (b) {
        const char *p = strchr((char *)b, '{'); if (p) p++;
        while (p && *p && g_nadm < 256) {
            while (*p && *p != '"' && *p != '}') p++;
            if (*p != '"') break;
            Admin *a = &g_adm[g_nadm]; memset(a, 0, sizeof *a);
            p = JStr(p, a->name, sizeof a->name);
            const char *o = strchr(p, '{'); if (!o) break;
            int d = 0; const char *e = o;
            for (; *e; e++) { if (*e == '{') d++; else if (*e == '}' && --d == 0) break; }
            char obj[4096]; size_t L = (size_t)(e - o) < sizeof obj - 1 ? (size_t)(e - o) : sizeof obj - 1; memcpy(obj, o, L); obj[L] = 0;
            char *q = strstr(obj, "\"identity\""); if (q && (q = strchr(q + 10, '"'))) { char t[64]; JStr(q, t, sizeof t); ToSteam64(t, a->sid); }
            q = strstr(obj, "\"flags\"");
            if (q && (q = strchr(q, '['))) {
                char *qe = strchr(q, ']');
                for (char *r = q; r && (!qe || r < qe); ) {
                    r = strchr(r, '"'); if (!r || (qe && r > qe)) break;
                    char t[64]; r = (char *)JStr(r, t, sizeof t);
                    if (a->flags[0]) strncat(a->flags, ",", sizeof a->flags - strlen(a->flags) - 1);
                    strncat(a->flags, t, sizeof a->flags - strlen(a->flags) - 1);
                }
            }
            if (a->sid[0]) g_nadm++;
            p = *e ? e + 1 : e;
        }
        free(b);
    }
    b = tpl_read(mp, &n, NULL);
    if (b) {
        for (int i = 0; i < g_nadm; i++) if (strstr((char *)b, g_adm[i].sid)) g_adm[i].mz = 1;
        /* MatchZy-only admins */
        for (const char *p = (char *)b; (p = strstr(p, "\"7656")) && g_nadm < 256; ) {
            char t[64]; p = JStr(p, t, sizeof t); char sid[24];
            if (!ToSteam64(t, sid)) continue;
            int have = 0; for (int i = 0; i < g_nadm; i++) if (!strcmp(g_adm[i].sid, sid)) have = 1;
            if (!have) { Admin *a = &g_adm[g_nadm++]; memset(a, 0, sizeof *a); strcpy(a->sid, sid); strcpy(a->name, sid); a->mz = 1; }
        }
        free(b);
    }
}
static void JPut(FILE *f, const char *s) { fputc('"', f); for (; *s; s++) { if (*s == '"' || *s == '\\') fputc('\\', f); fputc(*s, f); } fputc('"', f); }
static int AdminsSave(const Cfg *c)
{
    char cp[PATHN], mp[PATHN]; AdminsPaths(c, cp, mp);
    char d[PATHN]; snprintf(d, PATHN, "%s", cp); *strrchr(d, '/') = 0; tpl_mkdirs(d);
    FILE *f = fopen(cp, "w"); if (!f) { Log("ERROR: cannot write %s (%s)", cp, strerror(errno)); return 0; }
    fprintf(f, "{\n"); int first = 1;
    for (int i = 0; i < g_nadm; i++) {
        if (!g_adm[i].flags[0]) continue;
        fprintf(f, "%s  ", first ? "" : ",\n"); first = 0;
        JPut(f, g_adm[i].name[0] ? g_adm[i].name : g_adm[i].sid); fprintf(f, ": {\n    \"identity\": \"%s\",\n    \"flags\": [", g_adm[i].sid);
        char fl[512]; snprintf(fl, sizeof fl, "%s", g_adm[i].flags); int k = 0;
        for (char *t = strtok(fl, ","); t; t = strtok(NULL, ",")) { while (*t == ' ') t++; if (!*t) continue; fprintf(f, "%s", k++ ? ", " : ""); JPut(f, t); }
        fprintf(f, "]\n  }");
    }
    fprintf(f, "\n}\n"); fclose(f);
    snprintf(d, PATHN, "%s", mp); *strrchr(d, '/') = 0; tpl_mkdirs(d);
    f = fopen(mp, "w"); if (!f) { Log("ERROR: cannot write %s (%s)", mp, strerror(errno)); return 0; }
    fprintf(f, "{\n"); first = 1;
    for (int i = 0; i < g_nadm; i++) if (g_adm[i].mz) { fprintf(f, "%s  \"%s\": \"\"", first ? "" : ",\n", g_adm[i].sid); first = 0; }
    fprintf(f, "\n}\n"); fclose(f);
    return 1;
}
static void AdminsReload(const Cfg *c)
{
    RunState s; if (!StateRead(&s)) return;
    if (RconConnect(s.port, s.rcon, 1)) { char *o = RconExec("css_reloadadmins"); free(o); printf("sent css_reloadadmins (MatchZy reads its list on map change / restart)\n"); }
    (void)c;
}

/* ------------------------------------------------------------ maps */
static int MapOk(const char *n)
{
    static const char *bad[] = { "vanity", "graphics_settings", "lobby_mapveto", "workshop_preview", "_preview", "ui_", NULL };
    if (!strchr(n, '_')) return 0;
    for (int i = 0; bad[i]; i++) if (strstr(n, bad[i])) return 0;
    return 1;
}
static void ListMaps(const Cfg *c)
{
    char p[PATHN]; CsPath(c, "game/csgo/maps", p);
    DIR *d = opendir(p); if (!d) Die("no maps folder: %s", p);
    struct dirent *e; char *names[1024]; int n = 0;
    while ((e = readdir(d)) && n < 1024) {
        size_t L = strlen(e->d_name);
        if (L > 4 && !strcmp(e->d_name + L - 4, ".vpk")) { char t[256]; snprintf(t, sizeof t, "%.*s", (int)(L - 4), e->d_name); if (MapOk(t)) names[n++] = strdup(t); }
    }
    closedir(d);
    for (int i = 1; i < n; i++) for (int j = i; j > 0 && strcmp(names[j - 1], names[j]) > 0; j--) { char *t = names[j]; names[j] = names[j - 1]; names[j - 1] = t; }
    for (int i = 0; i < n; i++) { puts(names[i]); free(names[i]); }
}

/* ------------------------------------------------------------ map list (!rtv / !rtg), shared with the CS2128Vote plugin
   game/csgo/cfg/cs2launcher/maps.txt: mode <TAB> map <TAB> workshop id (0 = on the server) <TAB> in vote (1/0) <TAB> title */
typedef struct { int mode; char map[64]; unsigned long long ws; int vote; char title[128]; } MapEnt;
static MapEnt g_ml[600]; static int g_nml;

static void MlPath(const Cfg *c, const char *name, char *o) { char rel[96]; snprintf(rel, sizeof rel, "game/csgo/cfg/cs2launcher/%s", name); CsPath(c, rel, o); }
static void MlLoad(const Cfg *c)
{
    g_nml = 0; char p[PATHN]; MlPath(c, "maps.txt", p);
    FILE *f = fopen(p, "rb"); if (!f) return;
    char ln[1024];
    while (fgets(ln, sizeof ln, f) && g_nml < 600) {
        ln[strcspn(ln, "\r\n")] = 0; if (!ln[0] || ln[0] == '#') continue;
        char *fl[5] = { ln }; int n = 1;
        for (char *q = ln; *q && n < 5; q++) if (*q == '\t') { *q = 0; fl[n++] = q + 1; }
        if (n < 4) continue;
        int m = ModeIndex(fl[0]); if (m < 0 || !fl[1][0]) continue;
        MapEnt *e = &g_ml[g_nml++]; memset(e, 0, sizeof *e);
        e->mode = m; snprintf(e->map, sizeof e->map, "%s", fl[1]); e->ws = strtoull(fl[2], NULL, 10); e->vote = atoi(fl[3]) != 0;
        if (n > 4) snprintf(e->title, sizeof e->title, "%s", fl[4]);
    }
    fclose(f);
}
static void MlSave(const Cfg *c)
{
    char d[PATHN], p[PATHN]; CsPath(c, "game/csgo/cfg/cs2launcher", d); mkdir(d, 0755); MlPath(c, "maps.txt", p);
    FILE *f = fopen(p, "wb"); if (!f) { Log("WARNING: cannot write %s (%s)", p, strerror(errno)); return; }
    fputs("# CS2 128-Tick Server Launcher map list. mode<TAB>map<TAB>workshop id (0 = on the server)<TAB>in vote<TAB>title\n", f);
    for (int i = 0; i < g_nml; i++) fprintf(f, "%s\t%s\t%llu\t%d\t%s\n", MODES[g_ml[i].mode], g_ml[i].map, g_ml[i].ws, g_ml[i].vote, g_ml[i].title);
    fclose(f);
}
static int MlFind(int mode, const char *map, unsigned long long ws)
{
    for (int i = 0; i < g_nml; i++)
        if (g_ml[i].mode == mode && (ws ? g_ml[i].ws == ws : (!g_ml[i].ws && !strcasecmp(g_ml[i].map, map)))) return i;
    return -1;
}
static int FindFileDepth(const char *dir, const char *name, int depth)
{
    char p[PATHN + 300]; snprintf(p, sizeof p, "%s/%s", dir, name);
    if (access(p, F_OK) == 0) return 1;
    if (depth <= 0) return 0;
    DIR *d = opendir(dir); if (!d) return 0;
    struct dirent *e; int ok = 0;
    while (!ok && (e = readdir(d))) {
        if (e->d_name[0] == '.') continue;
        snprintf(p, sizeof p, "%s/%s", dir, e->d_name);
        if (IsDir(p)) ok = FindFileDepth(p, name, depth - 1);
    }
    closedir(d); return ok;
}
/* the server's own maps, for every mode they fit (CS:GO pack rules); returns how many were new */
static int MlMergeStock(const Cfg *c)
{
    char p[PATHN], rk[PATHN]; CsPath(c, "game/csgo/maps", p); CsPath(c, "game/csgo/addons/counterstrikesharp/plugins", rk);
    DIR *d = opendir(p); if (!d) return 0;
    struct dirent *e; int added = 0;
    while ((e = readdir(d))) {
        size_t L = strlen(e->d_name);
        if (L < 5 || strcmp(e->d_name + L - 4, ".vpk")) continue;
        char nm[64]; snprintf(nm, sizeof nm, "%.*s", (int)(L - 4), e->d_name);
        if (!MapOk(nm)) continue;
        size_t n2 = strlen(nm); if (n2 > 4 && nm[n2 - 4] == '_' && isdigit((unsigned char)nm[n2 - 3]) && isdigit((unsigned char)nm[n2 - 2]) && isdigit((unsigned char)nm[n2 - 1])) continue;
        int modes[NMODES], k = 0;
        if (!strncasecmp(nm, "am_", 3)) modes[k++] = MODE_ARENAS;
        else if (!strncasecmp(nm, "de_", 3) || !strncasecmp(nm, "cs_", 3)) {
            modes[k++] = 0; modes[k++] = 1; modes[k++] = 2; modes[k++] = MODE_DM;
            char js[80]; snprintf(js, sizeof js, "%s.json", nm);
            if (FindFileDepth(rk, js, 4)) modes[k++] = MODE_RETAKES;   /* Retakes needs spawns for the map */
        }
        for (int j = 0; j < k; j++)
            if (MlFind(modes[j], nm, 0) < 0 && g_nml < 600) {
                MapEnt *m = &g_ml[g_nml++]; memset(m, 0, sizeof *m);
                m->mode = modes[j]; snprintf(m->map, sizeof m->map, "%s", nm); m->vote = 1; added++;
            }
    }
    closedir(d); return added;
}
static unsigned long long ParseWorkshopId(const char *s)
{
    const char *q = strstr(s, "id="); q = q ? q + 3 : s;
    return isdigit((unsigned char)*q) ? strtoull(q, NULL, 10) : 0;
}
/* Steam Workshop title (no API key needed); 0 and a message on failure */
static int WorkshopTitle(unsigned long long id, char *title, size_t n, char *err, size_t en)
{
    char cmd[300];
    snprintf(cmd, sizeof cmd, "curl -fsS --max-time 20 -d itemcount=1 -d 'publishedfileids[0]=%llu' "
                              "https://api.steampowered.com/ISteamRemoteStorage/GetPublishedFileDetails/v1/ 2>&1", id);
    FILE *p = popen(cmd, "r"); if (!p) { snprintf(err, en, "cannot run curl"); return 0; }
    static char buf[65536]; size_t tot = fread(buf, 1, sizeof buf - 1, p); buf[tot] = 0; pclose(p);
    char *r = strstr(buf, "\"result\":"), *t = strstr(buf, "\"title\":\""), *a = strstr(buf, "\"consumer_app_id\":");
    if (!r) { snprintf(err, en, "could not reach the Steam Workshop: %.200s", buf); return 0; }
    if (atoi(r + 9) != 1 || !t) { snprintf(err, en, "Workshop item %llu not found (or not public)", id); return 0; }
    if (a && atoi(a + 18) != 730) { snprintf(err, en, "Workshop item %llu is not a Counter-Strike 2 item (app %d)", id, atoi(a + 18)); return 0; }
    size_t k = 0; t += 9;
    while (*t && *t != '"' && k + 4 < n) {
        if (*t == '\\' && t[1]) {
            t++;
            if (*t == 'u' && isxdigit((unsigned char)t[1])) {
                char hx[5] = { t[1], t[2], t[3], t[4], 0 }; unsigned v = (unsigned)strtoul(hx, NULL, 16); t += 5;
                if (v < 0x80) title[k++] = (char)v;
                else if (v < 0x800) { title[k++] = (char)(0xC0 | v >> 6); title[k++] = (char)(0x80 | (v & 63)); }
                else { title[k++] = (char)(0xE0 | v >> 12); title[k++] = (char)(0x80 | ((v >> 6) & 63)); title[k++] = (char)(0x80 | (v & 63)); }
                continue;
            }
        }
        title[k++] = *t++;
    }
    title[k] = 0;
    for (char *q = title; *q; q++) if (*q == '\t' || *q == '\r' || *q == '\n') *q = ' ';
    if (!title[0]) { snprintf(err, en, "Workshop item %llu has no title", id); return 0; }
    return 1;
}

/* at start: map list, state for the plugin, the plugin itself (plugin/CS2128Vote next to this program) */
static int RmTreeCb(const char *p, const struct stat *sb, int fl, struct FTW *fw) { (void)sb; (void)fl; (void)fw; return remove(p); }
static void RmTree(const char *p) { nftw(p, RmTreeCb, 16, FTW_DEPTH | FTW_PHYS); }
static int CopyTree(const char *src, const char *dst)
{
    DIR *d = opendir(src); if (!d) return 0;
    mkdir(dst, 0755); struct dirent *e; int ok = 1;
    while ((e = readdir(d))) {
        if (e->d_name[0] == '.') continue;
        char a[PATHN + 300], b[PATHN + 300]; snprintf(a, sizeof a, "%s/%s", src, e->d_name); snprintf(b, sizeof b, "%s/%s", dst, e->d_name);
        if (IsDir(a)) { ok &= CopyTree(a, b); continue; }
        FILE *in = fopen(a, "rb"), *out = in ? fopen(b, "wb") : NULL; char buf[8192]; size_t n;
        if (!in || !out) ok = 0;
        else while ((n = fread(buf, 1, sizeof buf, in)) > 0) if (fwrite(buf, 1, n, out) != n) { ok = 0; break; }
        if (in) fclose(in);
        if (out) fclose(out);
    }
    closedir(d); return ok;
}
static void MapsPrepareStart(const Cfg *c)
{
    MlLoad(c); MlMergeStock(c); MlSave(c);
    char p[PATHN]; MlPath(c, "state.txt", p);
    FILE *f = fopen(p, "wb"); if (f) { fprintf(f, "mode=%s\nlauncher=1\n", MODES[c->mode]); fclose(f); }
    MlPath(c, "switch.txt", p); unlink(p);
    int v = 0; for (int i = 0; i < g_nml; i++) v += g_ml[i].mode == c->mode && g_ml[i].vote;
    Log("Maps: %d in the %s vote (cs2-server maps).", v, MODES[c->mode]);
    if (c->noplug || !HasCss(c)) { Log("!rtv / !rtg need the plugins (cs2-server plugins, no --noplugins)."); return; }
    char exe[PATHN]; ssize_t L = readlink("/proc/self/exe", exe, sizeof exe - 1); if (L <= 0) return; exe[L] = 0;
    char *s = strrchr(exe, '/'); if (s) *s = 0;
    char src[PATHN + 32], dst[PATHN]; snprintf(src, sizeof src, "%s/plugin/CS2128Vote", exe);
    CsPath(c, "game/csgo/addons/counterstrikesharp/plugins/CS2128Vote", dst);
    if (!IsDir(src)) Log("WARNING: plugin/CS2128Vote is missing next to cs2-server - !rtv / !rtg are off. Unpack the whole download.");
    else if (CopyTree(src, dst)) Log("!rtv / !rtg plugin (CS2128Vote) in place.");
    else Log("WARNING: could not copy the !rtv / !rtg plugin to %s", dst);
    /* skins: copied when on; when off the plugin folder is removed (players' saved loadouts in configs/plugins/CS2128Skins stay) */
    snprintf(src, sizeof src, "%s/plugin/CS2128Skins", exe);
    CsPath(c, "game/csgo/addons/counterstrikesharp/plugins/CS2128Skins", dst);
    if (!c->skins) {
        if (IsDir(dst)) { RmTree(dst); Log("Skins plugin off (skins=0) - removed from the server."); }
    }
    else if (!IsDir(src)) Log("WARNING: plugin/CS2128Skins is missing next to cs2-server - !ws skins are off. Unpack the whole download.");
    else if (CopyTree(src, dst)) Log("!ws skins plugin (CS2128Skins) in place - LAN / -insecure use only (Valve's rules: a GSLT can be banned for skin plugins).");
    else Log("WARNING: could not copy the skins plugin to %s", dst);
}
/* !rtg: the plugin wrote switch.txt and quit the server */
static int TakeSwitch(Cfg *c)
{
    char p[PATHN]; MlPath(c, "switch.txt", p);
    FILE *f = fopen(p, "rb"); if (!f) return 0;
    char ln[512] = ""; if (!fgets(ln, sizeof ln, f)) ln[0] = 0; fclose(f); unlink(p);
    ln[strcspn(ln, "\r\n")] = 0;
    char *fl[3] = { ln }; int n = 1;
    for (char *q = ln; *q && n < 3; q++) if (*q == '\t') { *q = 0; fl[n++] = q + 1; }
    int m = n == 3 ? ModeIndex(fl[0]) : -1; if (m < 0) return 0;
    unsigned long long ws = strtoull(fl[2], NULL, 10);
    c->mode = m;
    if (ws) snprintf(c->map, sizeof c->map, "%llu", ws); else snprintf(c->map, sizeof c->map, "%s", fl[1]);
    return c->map[0] != 0;
}

/* cs2-server maps ... */
static int CmdMaps(Cfg *c, int argc, char **argv, int ai)
{
    const char *sub = ai < argc ? argv[ai++] : "list";
    if (!strcmp(sub, "server")) { ListMaps(c); return 0; }
    MlLoad(c);
    { char mp[PATHN]; CsPath(c, "game/csgo/maps", mp); if (IsDir(mp) && MlMergeStock(c)) MlSave(c); }
    if (!strcmp(sub, "list")) {
        int flt = ai < argc ? ModeIndex(argv[ai]) : -1;
        printf("%-4s %-12s %-34s %s\n", "vote", "mode", "map", "from");
        for (int pass = 0; pass < 2; pass++)
            for (int i = 0; i < g_nml; i++) {
                if ((pass == 0) != (g_ml[i].ws != 0) || (flt >= 0 && g_ml[i].mode != flt)) continue;
                char from[40]; if (g_ml[i].ws) snprintf(from, sizeof from, "Workshop %llu", g_ml[i].ws); else snprintf(from, sizeof from, "server");
                printf("%-4s %-12s %-34s %s\n", g_ml[i].vote ? "[x]" : "[ ]", MODES[g_ml[i].mode], g_ml[i].ws && g_ml[i].title[0] ? g_ml[i].title : g_ml[i].map, from);
            }
        return 0;
    }
    if (!strcmp(sub, "add")) {
        if (ai + 1 >= argc) Die("usage: maps add <Workshop link or ID> <mode>");
        unsigned long long id = ParseWorkshopId(argv[ai]); int m = ModeIndex(argv[ai + 1]);
        if (!id) Die("not a Workshop link or ID: %s", argv[ai]);
        if (m < 0) Die("unknown mode %s (competitive|wingman|practice|retakes|deathmatch|arenas)", argv[ai + 1]);
        char title[128], err[300];
        if (!WorkshopTitle(id, title, sizeof title, err, sizeof err)) Die("%s", err);
        int i = MlFind(m, "", id);
        if (i < 0) { if (g_nml >= 600) Die("map list full"); i = g_nml++; memset(&g_ml[i], 0, sizeof g_ml[i]); g_ml[i].mode = m; g_ml[i].ws = id; }
        g_ml[i].vote = 1; snprintf(g_ml[i].title, sizeof g_ml[i].title, "%s", title); snprintf(g_ml[i].map, sizeof g_ml[i].map, "%s", title);
        MlSave(c);
        printf("Added %s (%llu) to %s. The server downloads it from the Workshop the first time it loads.\n", title, id, MODES[m]);
        return 0;
    }
    if (!strcmp(sub, "remove") || !strcmp(sub, "vote")) {
        int isVote = !strcmp(sub, "vote");
        if (ai >= argc || (isVote && ai + 1 >= argc)) Die(isVote ? "usage: maps vote <map or Workshop ID> on|off [mode]" : "usage: maps remove <Workshop ID> [mode]");
        unsigned long long id = ParseWorkshopId(argv[ai]);
        int on = isVote ? (!strcmp(argv[ai + 1], "on") || !strcmp(argv[ai + 1], "1")) : 0;
        if (isVote && !on && strcmp(argv[ai + 1], "off") && strcmp(argv[ai + 1], "0")) Die("use on or off");
        int m = ai + (isVote ? 2 : 1) < argc ? ModeIndex(argv[ai + (isVote ? 2 : 1)]) : -1;
        int hit = 0;
        for (int i = 0; i < g_nml; i++) {
            if (m >= 0 && g_ml[i].mode != m) continue;
            if (!(id ? g_ml[i].ws == id : !strcasecmp(g_ml[i].map, argv[ai]))) continue;
            if (isVote) { g_ml[i].vote = on; hit++; continue; }
            if (!g_ml[i].ws) Die("maps on the server can't be removed - use: maps vote %s off", g_ml[i].map);
            memmove(&g_ml[i], &g_ml[i + 1], (g_nml - i - 1) * sizeof g_ml[0]); g_nml--; i--; hit++;
        }
        if (!hit) Die("no such map in the list (see: cs2-server maps list)");
        MlSave(c); printf("%s %d entr%s.\n", isVote ? (on ? "Put in the vote:" : "Left out of the vote:") : "Removed", hit, hit == 1 ? "y" : "ies");
        return 0;
    }
    Die("usage: maps [list [mode] | add <link|id> <mode> | remove <id> [mode] | vote <map|id> on|off [mode] | server]");
    return 1;
}

/* ------------------------------------------------------------ server start */
static void BuildArgv(const Cfg *c, char **av, char store[][512], int *ac)
{
    int n = 0, k = 0;
#define A(...) do { snprintf(store[k], 512, __VA_ARGS__); av[n++] = store[k++]; } while (0)
    /* deathmatch = Valve's Deathmatch (game_type 1, game_mode 2), which the Deathmatch plugin builds on; arenas = competitive rules */
    static const int gt[NMODES] = { 0, 0, 0, 0, 1, 0 }, gm[NMODES] = { 1, 2, 1, 1, 2, 1 };
    char host[200];
    if (c->tick > 64) snprintf(host, sizeof host, "%s [%d tick]", c->name, c->tick); else snprintf(host, sizeof host, "%s", c->name);
    A("./cs2.sh"); A("-dedicated"); A("-insecure"); A("-console"); A("-usercon");
    A("-port"); A("%d", c->port); A("-maxplayers"); A("%d", c->maxpl);
    A("+game_type"); A("%d", gt[c->mode]); A("+game_mode"); A("%d", gm[c->mode]);
    A(IsWorkshopId(c->map) ? "+host_workshop_map" : "+map"); A("%s", c->map[0] ? c->map : "de_dust2");
    A("+hostname"); A("%s", host);
    A("+sv_fps_max"); A("%d", c->tick == 64 ? 0 : c->tick);
    if (c->pass[0]) { A("+sv_password"); A("%s", c->pass); }
    A("+rcon_password"); A("%s", c->rcon);
    A("+sv_lan"); A("%d", c->lan ? 1 : 0);
    if (!c->lan && c->gslt[0]) { A("+sv_setsteamaccount"); A("%s", c->gslt); }
    A("+exec"); A("cs2launcher_%s.cfg", MODES[c->mode]);
    av[n] = NULL; *ac = n;
#undef A
}
static void ShownArgs(char **av, char *o, size_t n)
{
    o[0] = 0; int hide = 0;
    for (int i = 1; av[i]; i++) {
        const char *v = hide ? "****" : av[i];
        hide = !strcmp(av[i], "+sv_password") || !strcmp(av[i], "+rcon_password") || !strcmp(av[i], "+sv_setsteamaccount");
        strncat(o, " ", n - strlen(o) - 1);
        if (strchr(v, ' ')) { strncat(o, "\"", n - strlen(o) - 1); strncat(o, v, n - strlen(o) - 1); strncat(o, "\"", n - strlen(o) - 1); }
        else strncat(o, v, n - strlen(o) - 1);
    }
}

/* Linux servers need the Steam client library at ~/.steam/sdk64/steamclient.so */
static void EnsureSteamClient(const Cfg *c)
{
    const char *h = getenv("HOME"); if (!h) return;
    char dst[PATHN], src[PATHN]; snprintf(dst, PATHN, "%s/.steam/sdk64/steamclient.so", h);
    if (tpl_exists(dst)) return;
    snprintf(src, PATHN, "%s/linux64/steamclient.so", c->steamcmd);
    if (!tpl_exists(src)) { Log("WARNING: %s is missing and SteamCMD's copy (%s) was not found - the server may fail with 'steamclient.so' errors. Run: cs2-server install", dst, src); return; }
    char d[PATHN]; snprintf(d, PATHN, "%s/.steam/sdk64", h); tpl_mkdirs(d);
    size_t n; uint8_t *b = tpl_read(src, &n, NULL);
    if (b && tpl_write_file(dst, b, n, 0755, NULL)) Log("Copied SteamCMD's steamclient.so to %s", dst);
    else Log("WARNING: could not copy steamclient.so to %s", dst);
    free(b);
}

static volatile sig_atomic_t g_stop = 0, g_child = 0;
static void OnSig(int s) { g_stop = 1; if (g_child > 0) kill((pid_t)g_child, s == SIGINT ? SIGINT : SIGTERM); }

static void AutoRcon(Cfg *c)
{
    if (c->rcon[0]) return;
    static const char al[] = "ABCDEFGHJKLMNPQRSTUVWXYZabcdefghijkmnopqrstuvwxyz23456789";
    uint8_t r[20]; if (getrandom(r, sizeof r, 0) != (ssize_t)sizeof r) { for (int i = 0; i < 20; i++) r[i] = (uint8_t)(rand() ^ (int)time(NULL)); }
    for (int i = 0; i < 20; i++) c->rcon[i] = al[r[i] % (sizeof al - 1)];
    c->rcon[20] = 0;
}

static void BanCheck(int port, const char *pw);

static int CmdStart(Cfg *c)
{
    if (!HasServer(c)) Die("no Linux CS2 server in %s - run: cs2-server install", c->root);
    RunState rs;
    if (StateRead(&rs)) Die("a server started by cs2-server is already running (pid %ld). Stop it first: cs2-server stop", (long)rs.launcher);
    char ld[PATHN], lp[PATHN + 64]; LogDir(ld);
    time_t t = time(NULL); struct tm tm; localtime_r(&t, &tm);
    snprintf(lp, sizeof lp, "%s/server_%04d%02d%02d_%02d%02d%02d.log", ld, tm.tm_year + 1900, tm.tm_mon + 1, tm.tm_mday, tm.tm_hour, tm.tm_min, tm.tm_sec);
    g_logf = fopen(lp, "w");
    Log("cs2-server %s - LAN / -insecure servers only. Players must use the same tick rate. Log: %s", APP_VER, lp);
    AutoRcon(c);

    /* plugins / mode */
    if (c->noplug) { if (HasCss(c)) RunHelper("metamod", c->root, "off"); }
    else if (HasCss(c)) { RunHelper("metamod", c->root, "on"); RunHelper("set-mode", c->root, MODES[c->mode]); }
    else Log("Plugins are not installed (cs2-server plugins) - running stock CS2 rules for %s.%s", MODES[c->mode],
             c->mode >= MODE_RETAKES ? " WARNING: this mode needs the plugins." : "");
    if (c->mode == MODE_ARENAS && !IsWorkshopId(c->map))
        Log("Note: arenas needs an arena map (am_...) for more than one pair: set the map to its Workshop ID (cs2-server config set map <id>).");
    WriteModeCfg(c);
    WritePluginCfg(c);
    MapsPrepareStart(c);

    /* tick */
    if (c->tick > 64) {
        Log("Patching to %d tick...", c->tick);
        if (!tpl_apply(c->root, c->tick, Log)) { Log("Not starting: the server would not be at %d tick. Use --tick 64 to run unpatched.", c->tick); tpl_restore(c->root, Log); return 1; }
    } else {
        int s = tpl_status(c->root, NULL);
        if (s != 64) { Log("Restoring 64 tick..."); tpl_restore(c->root, Log); }
    }
    EnsureSteamClient(c);

    char *av[64]; static char store[64][512]; int ac;
    BuildArgv(c, av, store, &ac);
    char shown[4096]; ShownArgs(av, shown, sizeof shown);
    char gdir[PATHN]; CsPath(c, "game", gdir);

    struct sigaction sa; memset(&sa, 0, sizeof sa); sa.sa_handler = OnSig; sigaction(SIGINT, &sa, NULL); sigaction(SIGTERM, &sa, NULL); sigaction(SIGHUP, &sa, NULL);
    time_t crashes[5] = { 0 }; int nc = 0, rc = 0;
    rs.launcher = getpid(); rs.port = c->port; rs.tick = c->tick; snprintf(rs.rcon, sizeof rs.rcon, "%s", c->rcon); snprintf(rs.root, sizeof rs.root, "%s", c->root);
    for (;;) {
        Log("Starting: game/cs2.sh%s", shown);
        time_t t0 = time(NULL);
        pid_t p = fork();
        if (p < 0) { Log("ERROR: fork failed (%s)", strerror(errno)); rc = 1; break; }
        if (p == 0) {
            signal(SIGINT, SIG_DFL); signal(SIGTERM, SIG_DFL); signal(SIGHUP, SIG_DFL);
            if (chdir(gdir)) { perror("chdir"); _exit(126); }
            execv("./cs2.sh", av);
            /* no cs2.sh (older layouts): run the binary with its library path */
            char lib[PATHN]; snprintf(lib, PATHN, "%s/bin/linuxsteamrt64", gdir); setenv("LD_LIBRARY_PATH", lib, 1);
            av[0] = "bin/linuxsteamrt64/cs2"; execv(av[0], av);
            perror("exec cs2"); _exit(127);
        }
        g_child = p; rs.server = p; StateWrite(&rs);
        Log("Server running (pid %ld), %d tick, mode %s, port %d. Type console commands here; Ctrl+C or 'cs2-server stop' stops it.", (long)p, c->tick, MODES[c->mode], c->port);
        int st = 0, lastBan = 0;
        for (;;) {
            pid_t w = waitpid(p, &st, WNOHANG);
            if (w == p) break;
            if (w < 0 && errno != EINTR) break;
            sleep(1);
            if (++lastBan >= 15 && !g_stop) { lastBan = 0; BanCheck(c->port, c->rcon); }
        }
        g_child = 0;
        if (g_stop) { Log("Server stopped."); break; }
        if (TakeSwitch(c)) {
            /* !rtg: the players voted for another game mode; restart the server in it */
            Log("!rtg vote: restarting in %s on %s.", MODES[c->mode], c->map);
            CfgSave(c);
            if (HasCss(c) && !c->noplug) RunHelper("set-mode", c->root, MODES[c->mode]);
            WriteModeCfg(c); WritePluginCfg(c); MapsPrepareStart(c);
            BuildArgv(c, av, store, &ac); ShownArgs(av, shown, sizeof shown);
            continue;
        }
        if (WIFSIGNALED(st)) Log("Server exited unexpectedly after %ld s: killed by signal %d (%s).", (long)(time(NULL) - t0), WTERMSIG(st), strsignal(WTERMSIG(st)));
        else Log("Server exited unexpectedly after %ld s: exit code %d.", (long)(time(NULL) - t0), WEXITSTATUS(st));
        time_t now = time(NULL); crashes[nc++ % 5] = now;
        int recent = 0; for (int i = 0; i < 5; i++) if (crashes[i] && now - crashes[i] < 180) recent++;
        if (recent >= 3) {
            Log("Exited %d times in 3 minutes - not restarting. Full log: %s", recent, lp);
            Log("To find the cause try: --tick 64 --noplugins (plain server)%s", c->tick > 64 ? ", then --tick N --noplugins (tick patch)" : "");
            rc = 1; break;
        }
        Log("Restarting in 5 s...");
        for (int i = 0; i < 5 && !g_stop; i++) sleep(1);
        if (g_stop) break;
    }
    StateClear();
    if (c->tick > 64) { Log("Restoring 64 tick..."); tpl_restore(c->root, Log); }
    if (g_logf) { fclose(g_logf); g_logf = NULL; }
    return rc;
}

/* bans: steamid64|name lines; players in the list are kicked when seen (status_json over RCON) */
static void BanCheck(int port, const char *pw)
{
    char bp[PATHN]; BansPath(bp);
    size_t n; uint8_t *b = tpl_read(bp, &n, NULL); if (!b || !n) { free(b); return; }
    if (g_rs < 0 && !RconConnect(port, pw, 1)) { free(b); return; }
    char *o = RconExec("status_json");
    if (!o) { close(g_rs); g_rs = -1; free(b); return; }
    for (char *ln = strtok((char *)b, "\n"); ln; ln = strtok(NULL, "\n")) {
        char sid[24]; if (!ToSteam64(ln, sid)) continue;
        char *at = strstr(o, sid); if (!at) continue;
        /* find the userid of that client object: search backwards for "userid" */
        char *obj = at; while (obj > o && *obj != '{') obj--;
        char *u = strstr(obj, "\"userid\""); if (!u) u = strstr(obj, "\"user_id\"");
        if (u && u < at + 400) {
            u = strchr(u, ':'); if (!u) continue;
            char cmd[64]; snprintf(cmd, sizeof cmd, "kickid %d \"Banned\"", atoi(u + 1));
            char *r = RconExec(cmd); free(r);
            Log("Kicked banned player %s", sid);
        }
    }
    free(o); free(b);
}

/* ------------------------------------------------------------ install */
static int CmdInstall(const Cfg *c)
{
    char sc[PATHN]; snprintf(sc, PATHN, "%s/steamcmd.sh", c->steamcmd);
    RunState rs; if (StateRead(&rs)) Die("the server is running - stop it first");
    if (!tpl_exists(sc)) {
        Log("Getting SteamCMD into %s...", c->steamcmd);
        if (RunHelper("steamcmd", c->steamcmd, NULL) != 0 || !tpl_exists(sc)) Die("could not get SteamCMD");
    } else Log("Using SteamCMD: %s", sc);
    if (tpl_is_cs2(c->root)) { Log("Restoring 64 tick before the update..."); tpl_restore(c->root, Log); }
    tpl_mkdirs(c->root);
    Log("Installing / updating the CS2 dedicated server (app 730) into %s - about 35 GB the first time.", c->root);
    pid_t p = fork();
    if (p == 0) {
        execl("/bin/bash", "bash", sc, "+force_install_dir", c->root, "+login", "anonymous", "+app_update", "730", "validate", "+quit", (char *)NULL);
        execl("/bin/sh", "sh", sc, "+force_install_dir", c->root, "+login", "anonymous", "+app_update", "730", "validate", "+quit", (char *)NULL);
        _exit(127);
    }
    int st = 0; while (waitpid(p, &st, 0) < 0 && errno == EINTR) {}
    int rc = WIFEXITED(st) ? WEXITSTATUS(st) : 128;
    if (!HasServer(c)) { Log("ERROR: SteamCMD finished (code %d) but there is no game/bin/linuxsteamrt64/cs2 in %s. Run install again.", rc, c->root); return 1; }
    Log("CS2 server installed (SteamCMD code %d).", rc);
    EnsureSteamClient(c);
    char inf[PATHN]; CsPath(c, "game/csgo/steam.inf", inf);
    size_t n; uint8_t *b = tpl_read(inf, &n, NULL);
    if (b) { char *v = strstr((char *)b, "PatchVersion="); if (v) { v[strcspn(v, "\r\n")] = 0; Log("Build: %s", v + 13); } free(b); }
    int s = tpl_status(c->root, Log);
    Log("Tick state: %s", s == 64 ? "64 tick (original)" : "unknown");
    return 0;
}

/* ------------------------------------------------------------ connection info */
static void CmdConnect(const Cfg *c)
{
    RunState rs; int running = StateRead(&rs);
    int port = running ? rs.port : c->port;
    printf("Server: %s, %d tick, mode %s, %s\n", running ? "running" : "not running", running ? rs.tick : c->tick, MODES[c->mode], c->lan ? "LAN (sv_lan 1)" : "Internet (sv_lan 0)");
    struct ifaddrs *ia, *i;
    if (!getifaddrs(&ia)) {
        for (i = ia; i; i = i->ifa_next) {
            if (!i->ifa_addr || i->ifa_addr->sa_family != AF_INET) continue;
            char ip[64]; inet_ntop(AF_INET, &((struct sockaddr_in *)i->ifa_addr)->sin_addr, ip, sizeof ip);
            if (!strncmp(ip, "127.", 4)) continue;
            printf("LAN (%s):  connect %s:%d%s%s\n", i->ifa_name, ip, port, c->pass[0] ? "; password " : "", c->pass);
            printf("           steam://connect/%s:%d%s%s\n", ip, port, c->pass[0] ? "/" : "", c->pass);
        }
        freeifaddrs(ia);
    }
    FILE *f = popen("curl -fsS -m 5 https://api.ipify.org 2>/dev/null", "r");
    char ext[64] = ""; if (f) { if (!fgets(ext, sizeof ext, f)) ext[0] = 0; pclose(f); ext[strcspn(ext, "\r\n")] = 0; }
    if (ext[0]) {
        printf("Internet:  connect %s:%d%s%s\n", ext, port, c->pass[0] ? "; password " : "", c->pass);
        if (c->lan) printf("           (sv_lan is 1: internet players cannot join; set lan=0 and forward UDP %d)\n", port);
        else printf("           forward UDP %d (and TCP %d for RCON only if you need it remotely - not recommended)\n", port, port);
    } else printf("Internet:  external IP unknown (no internet or curl missing)\n");
    printf("Password:  %s\n", c->pass[0] ? c->pass : "(none)");
}

/* ------------------------------------------------------------ usage */
static void Usage(void)
{
    printf(
"cs2-server %s - CS2 128-Tick Linux Server (LAN / -insecure servers only)\n\n"
"Usage: cs2-server [--config FILE] <command> [options]\n\n"
"Setup\n"
"  config show | config set <key> <value>   keys: root steamcmd tick mode map port maxplayers\n"
"                                            name lan noplugins skins password rcon gslt\n"
"  install                     SteamCMD install / update of the server (restores 64 tick first)\n"
"  plugins                     Metamod, CounterStrikeSharp, MatchZy 0.9.3, Retakes 3.1.2, InstaDefuse 2.0.0\n"
"                              CS2-Deathmatch (latest), K4-Arenas 2.0.8 + bots add-on\n"
"  check                       server build and plugin versions vs latest\n"
"  mode <competitive|wingman|practice|retakes|deathmatch|arenas>\n"
"                              deathmatch: CS2-Deathmatch plugin + expert bots filling the free slots\n"
"                              deathmatch and arenas: AK-47 + Desert Eagle only\n"
"                              arenas: K4-Arenas 1v1 ladder (+ bots); use an am_ map: --map <Workshop ID>\n"
"Run\n"
"  start [options]             run in the foreground (use tmux/screen or 'systemd'); restores 64 on exit\n"
"     --tick 64|128|256 --mode M --map M --port N --maxplayers N --name S --password S\n"
"     --rcon S --lan | --internet --gslt TOKEN --noplugins\n"
"     --skins | --noskins     !ws skins plugin on (default) / off  (options are saved)\n"
"  stop                        stop the server started with 'start'\n"
"  status                      running state, tick state of the server files, plugins\n"
"  systemd                     print a systemd service unit for this user and config\n"
"Tick\n"
"  tick                        tick state of the server files\n"
"  patch <128|256>             patch the files now (server must be stopped)\n"
"  restore                     put the original files back exactly (64 tick)\n"
"Live (RCON on localhost)\n"
"  rcon <command...>           run a console command and print the reply\n"
"  players                     status\n"
"  kick <userid> [reason]\n"
"  ban <profile> / unban <profile> / bans   banned players are kicked on sight\n"
"  map <name>                  changelevel\n"
"  maps [list [mode]]          the !rtv / !rtg map list ([x] = in the vote)\n"
"  maps add <link|id> <mode>   add a Steam Workshop map for a game mode\n"
"  maps remove <id> [mode]     remove a Workshop map\n"
"  maps vote <map|id> on|off [mode]   put a map in / leave it out of the vote\n"
"  maps server                 list the maps installed on the server\n"
"  match <file.json>           load a MatchZy match file (matchzy_loadmatch)\n"
"  endmatch                    css_endmatch\n"
"  admins [list] | admins add <profile> [flags] [--matchzy] | admins remove <profile>\n"
"                              profile: link, SteamID64, STEAM_0:x:y, [U:1:n] or custom URL name\n"
"                              flags: comma list, default @css/root\n"
"  connect                     connection info (local / external IP, port, password)\n\n"
"Settings: %s\n", APP_VER, g_cfgPath);
}

static void PrintCfg(const Cfg *c)
{
    printf("root=%s\nsteamcmd=%s\ntick=%d\nmode=%s\nmap=%s\nport=%d\nmaxplayers=%d\nname=%s\nlan=%d\nnoplugins=%d\nskins=%d\npassword=%s\nrcon=%s\ngslt=%s\n",
           c->root, c->steamcmd, c->tick, MODES[c->mode], c->map, c->port, c->maxpl, c->name, c->lan, c->noplug, c->skins,
           c->pass[0] ? "****" : "", c->rcon[0] ? "****" : "(automatic)", c->gslt[0] ? "****" : "");
}

/* --opt value pairs into the config */
static void ApplyOpts(Cfg *c, int argc, char **argv, int from)
{
    for (int i = from; i < argc; i++) {
        const char *a = argv[i];
        if (!strcmp(a, "--lan")) { c->lan = 1; continue; }
        if (!strcmp(a, "--internet")) { c->lan = 0; continue; }
        if (!strcmp(a, "--noplugins")) { c->noplug = 1; continue; }
        if (!strcmp(a, "--plugins")) { c->noplug = 0; continue; }
        if (!strcmp(a, "--skins")) { c->skins = 1; continue; }
        if (!strcmp(a, "--noskins")) { c->skins = 0; continue; }
        if (strncmp(a, "--", 2) || i + 1 >= argc) Die("unknown option '%s' (see cs2-server help)", a);
        const char *k = a + 2, *v = argv[++i];
        if (!strcmp(k, "pass")) k = "password";
        if (!CfgSet(c, k, v)) Die("bad value for %s: '%s'", a, v);
    }
}

int main(int argc, char **argv)
{
    int ai = 1;
    if (ai + 1 < argc && !strcmp(argv[ai], "--config")) { snprintf(g_cfgPath, PATHN, "%s", argv[ai + 1]); ai += 2; }
    if (!g_cfgPath[0]) { char d[PATHN]; XdgDir("XDG_CONFIG_HOME", ".config", "", d); snprintf(g_cfgPath, PATHN, "%s/server.conf", d); }
    umask(022);
    Cfg c; CfgLoad(&c);
    if (ai >= argc || !strcmp(argv[ai], "help") || !strcmp(argv[ai], "--help") || !strcmp(argv[ai], "-h")) { Usage(); return 0; }
    const char *cmd = argv[ai++];

    if (!strcmp(cmd, "version") || !strcmp(cmd, "--version")) { printf("cs2-server %s (Linux tables: %d build(s))\n", APP_VER, TPL_NBUILDS); return 0; }
    if (!strcmp(cmd, "config")) {
        if (ai >= argc || !strcmp(argv[ai], "show")) { PrintCfg(&c); return 0; }
        if (!strcmp(argv[ai], "set") && ai + 2 < argc) { if (!CfgSet(&c, argv[ai + 1], argv[ai + 2])) Die("bad key or value"); CfgSave(&c); printf("saved %s\n", g_cfgPath); return 0; }
        Die("usage: config show | config set <key> <value>");
    }
    if (!strcmp(cmd, "install")) return CmdInstall(&c);
    if (!strcmp(cmd, "plugins")) {
        if (!HasServer(&c)) Die("no Linux CS2 server in %s - run: cs2-server install", c.root);
        int r = RunHelper("install-plugins", c.root, NULL);
        if (r == 0) RunHelper("set-mode", c.root, MODES[c.mode]);
        return r;
    }
    if (!strcmp(cmd, "check")) return RunHelper("check", c.root, NULL);
    if (!strcmp(cmd, "mode")) {
        if (ai >= argc || ModeIndex(argv[ai]) < 0) Die("usage: mode competitive|wingman|practice|retakes|deathmatch|arenas");
        c.mode = ModeIndex(argv[ai]); CfgSave(&c);
        int r = RunHelper("set-mode", c.root, MODES[c.mode]);
        RunState rs; if (StateRead(&rs)) printf("Restart the server for the mode change to take effect.\n");
        return r;
    }
    if (!strcmp(cmd, "start")) { ApplyOpts(&c, argc, argv, ai); CfgSave(&c); return CmdStart(&c); }
    if (!strcmp(cmd, "stop")) {
        RunState rs; if (!StateRead(&rs)) { printf("No server started by cs2-server is running.\n"); return 0; }
        kill(rs.launcher, SIGTERM); printf("Stopping (pid %ld)...\n", (long)rs.launcher);
        for (int i = 0; i < 60 && kill(rs.launcher, 0) == 0; i++) usleep(500000);
        if (kill(rs.launcher, 0) == 0) { printf("Still running after 30 s.\n"); return 1; }
        printf("Stopped; the files are back at 64 tick.\n"); return 0;
    }
    if (!strcmp(cmd, "status")) {
        RunState rs; int r = StateRead(&rs);
        if (r) printf("Running: launcher pid %ld, server pid %ld, port %d, %d tick\n", (long)rs.launcher, (long)rs.server, rs.port, rs.tick);
        else printf("Not running.\n");
        printf("Server folder: %s%s\n", c.root, HasServer(&c) ? "" : "  (no server installed)");
        if (HasServer(&c)) { int s = tpl_status(c.root, Log); printf("Files: %s\n", s == 64 ? "64 tick (original)" : s > 64 ? "patched" : "mixed / unknown"); }
        printf("Plugins: %s\n", HasCss(&c) ? (c.noplug ? "installed, off (--noplugins)" : "installed") : "not installed");
        printf("Mode: %s\n", MODES[c.mode]);
        return 0;
    }
    if (!strcmp(cmd, "tick")) { int s = tpl_status(c.root, Log); printf("%s\n", s == 64 ? "64 tick (original)" : s > 64 ? "patched" : "mixed / unknown"); return 0; }
    if (!strcmp(cmd, "patch")) {
        if (ai >= argc) Die("usage: patch 128|256");
        RunState rs; if (StateRead(&rs)) Die("the server is running - stop it first");
        return tpl_apply(c.root, atoi(argv[ai]), Log) ? 0 : 1;
    }
    if (!strcmp(cmd, "restore")) {
        RunState rs; if (StateRead(&rs)) Die("the server is running - stop it first");
        return tpl_restore(c.root, Log) ? 0 : 1;
    }
    if (!strcmp(cmd, "systemd")) {
        char self[PATHN]; ssize_t n = readlink("/proc/self/exe", self, sizeof self - 1); if (n < 0) n = 0; self[n] = 0;
        const char *u = getenv("USER");
        printf("# save as /etc/systemd/system/cs2-server.service, then: sudo systemctl daemon-reload && sudo systemctl enable --now cs2-server\n"
               "[Unit]\nDescription=CS2 dedicated server (cs2-server, LAN / -insecure)\nAfter=network-online.target\nWants=network-online.target\n\n"
               "[Service]\nType=simple\nUser=%s\nExecStart=%s --config %s start\nKillSignal=SIGTERM\nTimeoutStopSec=40\nRestart=on-failure\nRestartSec=10\n\n"
               "[Install]\nWantedBy=multi-user.target\n", u ? u : "cs2", self, g_cfgPath);
        return 0;
    }
    if (!strcmp(cmd, "maps")) return CmdMaps(&c, argc, argv, ai);
    if (!strcmp(cmd, "connect")) { CmdConnect(&c); return 0; }
    if (!strcmp(cmd, "admins")) {
        AdminsLoad(&c);
        const char *sub = ai < argc ? argv[ai] : "list";
        if (!strcmp(sub, "list")) {
            if (!g_nadm) printf("No admins.\n");
            for (int i = 0; i < g_nadm; i++) printf("%-17s  %-24s  %s%s\n", g_adm[i].sid, g_adm[i].name, g_adm[i].flags[0] ? g_adm[i].flags : "-", g_adm[i].mz ? "  +MatchZy" : "");
            return 0;
        }
        if (!strcmp(sub, "add") && ai + 1 < argc) {
            char sid[24], name[96]; if (!ResolveProfile(argv[ai + 1], sid, name, sizeof name)) Die("could not resolve '%s'", argv[ai + 1]);
            const char *flags = "@css/root"; int mz = 0;
            for (int i = ai + 2; i < argc; i++) { if (!strcmp(argv[i], "--matchzy")) mz = 1; else flags = argv[i]; }
            Admin *a = NULL; for (int i = 0; i < g_nadm; i++) if (!strcmp(g_adm[i].sid, sid)) a = &g_adm[i];
            if (!a) { if (g_nadm >= 256) Die("too many admins"); a = &g_adm[g_nadm++]; memset(a, 0, sizeof *a); strcpy(a->sid, sid); }
            snprintf(a->name, sizeof a->name, "%s", name); snprintf(a->flags, sizeof a->flags, "%s", flags); a->mz = mz || a->mz;
            if (!AdminsSave(&c)) return 1;
            printf("Admin %s (%s): %s%s\n", name, sid, flags, a->mz ? " + MatchZy admin" : "");
            AdminsReload(&c); return 0;
        }
        if (!strcmp(sub, "remove") && ai + 1 < argc) {
            char sid[24]; if (!ToSteam64(argv[ai + 1], sid)) { char nm[96]; if (!ResolveProfile(argv[ai + 1], sid, nm, sizeof nm)) Die("could not resolve '%s'", argv[ai + 1]); }
            int k = 0; for (int i = 0; i < g_nadm; i++) if (strcmp(g_adm[i].sid, sid)) g_adm[k++] = g_adm[i];
            if (k == g_nadm) { printf("%s is not an admin.\n", sid); return 1; }
            g_nadm = k; if (!AdminsSave(&c)) return 1;
            printf("Removed %s.\n", sid); AdminsReload(&c); return 0;
        }
        Die("usage: admins [list] | admins add <profile> [flags] [--matchzy] | admins remove <profile>");
    }
    if (!strcmp(cmd, "bans")) { char bp[PATHN]; BansPath(bp); size_t n; uint8_t *b = tpl_read(bp, &n, NULL); printf("%s", b && n ? (char *)b : "No bans.\n"); printf("(%s)\n", bp); free(b); return 0; }
    if (!strcmp(cmd, "ban") || !strcmp(cmd, "unban")) {
        if (ai >= argc) Die("usage: %s <profile>", cmd);
        char sid[24], name[96]; if (!ResolveProfile(argv[ai], sid, name, sizeof name)) Die("could not resolve '%s'", argv[ai]);
        char bp[PATHN]; BansPath(bp); size_t n; uint8_t *b = tpl_read(bp, &n, NULL);
        FILE *f = fopen(bp, "w"); if (!f) Die("cannot write %s", bp);
        if (b) for (char *ln = strtok((char *)b, "\n"); ln; ln = strtok(NULL, "\n")) { char s2[24]; if (ToSteam64(ln, s2) && !strcmp(s2, sid)) continue; fprintf(f, "%s\n", ln); }
        if (!strcmp(cmd, "ban")) fprintf(f, "%s|%s\n", sid, name);
        fclose(f); free(b);
        printf("%s %s (%s).%s\n", !strcmp(cmd, "ban") ? "Banned" : "Unbanned", name, sid, !strcmp(cmd, "ban") ? " They are kicked whenever they show up while 'start' runs." : "");
        return 0;
    }

    /* live commands over RCON */
    char line[8192] = "";
    if (!strcmp(cmd, "rcon")) {
        if (ai >= argc) Die("usage: rcon <command...>");
        for (int i = ai; i < argc; i++) { if (i > ai) strncat(line, " ", sizeof line - strlen(line) - 1); strncat(line, argv[i], sizeof line - strlen(line) - 1); }
    } else if (!strcmp(cmd, "players")) strcpy(line, "status");
    else if (!strcmp(cmd, "kick")) {
        if (ai >= argc) Die("usage: kick <userid> [reason]");
        snprintf(line, sizeof line, "kickid %d \"%s\"", atoi(argv[ai]), ai + 1 < argc ? argv[ai + 1] : "Kicked by admin");
    } else if (!strcmp(cmd, "map")) {
        if (ai >= argc) Die("usage: map <name>  (cs2-server maps lists them)");
        for (const char *q = argv[ai]; *q; q++) if (!(*q == '_' || *q == '-' || (*q >= 'a' && *q <= 'z') || (*q >= 'A' && *q <= 'Z') || (*q >= '0' && *q <= '9'))) Die("bad map name");
        snprintf(line, sizeof line, "changelevel %s", argv[ai]);
    } else if (!strcmp(cmd, "endmatch")) strcpy(line, "css_endmatch");
    else if (!strcmp(cmd, "match")) {
        if (ai >= argc) Die("usage: match <file.json>");
        size_t n; uint8_t *b = tpl_read(argv[ai], &n, NULL); if (!b) Die("cannot read %s", argv[ai]);
        RunState rs; const char *root = StateRead(&rs) ? rs.root : c.root;
        char dst[PATHN]; snprintf(dst, PATHN, "%s/game/csgo/cs2launcher_match.json", root);
        if (!tpl_write_file(dst, b, n, 0644, NULL)) Die("cannot write %s", dst);
        free(b);
        strcpy(line, "matchzy_loadmatch cs2launcher_match.json");
    } else { fprintf(stderr, "unknown command '%s'\n\n", cmd); Usage(); return 2; }

    RconOpen(&c, 0);
    char *o = RconExec(line);
    if (!o) Die("RCON: no reply");
    fputs(o, stdout); if (o[0] && o[strlen(o) - 1] != '\n') putchar('\n');
    if (!o[0]) printf("(no output - CS2 prints some replies only on the server console)\n");
    free(o); close(g_rs);
    return 0;
}

#!/bin/sh
# cs2server.sh - helper for the Linux CS2 server tool (embedded in cs2-server, run with sh).
# Usage: sh cs2server.sh <action> <serverRoot> [arg]
#   steamcmd <dir>                download SteamCMD (steamcmd_linux.tar.gz) into <dir>
#   install-plugins <root>        Metamod (latest 2.0), CounterStrikeSharp (latest, linux with runtime),
#                                 MatchZy 0.9.3, RetakesPlugin 3.1.2, cs2-instadefuse 2.0.0,
#                                 CS2-Deathmatch (latest), K4-Arenas 2.0.8 (+ its bots add-on)
#   set-mode <root> <mode>        competitive|wingman|practice|retakes|deathmatch|arenas
#                                 (moves plugins in/out of plugins/disabled)
#   metamod <root> on|off         add/remove the Metamod line in gameinfo.gi
#   check <root>                  CS2 build vs latest CounterStrikeSharp / plugin versions
#   resolve <text>                Steam profile -> "SteamID64 Name"
# Needs: curl, tar, unzip, find (standard on server distros).
set -eu
UA='cs2-server-launcher'
say() { printf '%s\n' "$*"; }
die() { printf 'ERROR: %s\n' "$*" >&2; exit 1; }
need() { for t in "$@"; do command -v "$t" >/dev/null 2>&1 || die "'$t' is not installed (e.g. sudo apt install $t)"; done; }

csgo() { printf '%s/game/csgo' "$1"; }
cssdir() { printf '%s/game/csgo/addons/counterstrikesharp' "$1"; }
statefile() { printf '%s/cs2launcher_components.txt' "$1"; }

state_get() { # root key
  f=$(statefile "$1"); [ -f "$f" ] || return 0
  grep -m1 "^$2=" "$f" 2>/dev/null | cut -d= -f2- || true
}
state_set() { # root key value
  f=$(statefile "$1"); t="$f.tmp"
  { [ -f "$f" ] && grep -v "^$2=" "$f" || true; printf '%s=%s\n' "$2" "$3"; } | sort > "$t"; mv "$t" "$f"
}

WORK=''
cleanup() { if [ -n "$WORK" ]; then rm -rf "$WORK"; fi; }
trap cleanup EXIT INT TERM
work() { [ -n "$WORK" ] || WORK=$(mktemp -d "${TMPDIR:-/tmp}/cs2l.XXXXXX"); }

fetch() { curl -fsSL --retry 3 -A "$UA" "$@"; }
ghapi() { # url -> json (uses $GITHUB_TOKEN if set, only for the API rate limit)
  if [ -n "${GITHUB_TOKEN:-}" ]; then fetch -H 'Accept: application/vnd.github+json' -H "Authorization: Bearer $GITHUB_TOKEN" "$1"
  else fetch -H 'Accept: application/vnd.github+json' "$1"; fi
}
gh_release() { # repo tag(optional) -> json on stdout
  if [ -n "${2:-}" ]; then
    ghapi "https://api.github.com/repos/$1/releases/tags/$2" 2>/dev/null ||
    ghapi "https://api.github.com/repos/$1/releases/tags/v$2" ||
    die "GitHub: cannot get release $1 $2"
  else
    ghapi "https://api.github.com/repos/$1/releases/latest" || die "GitHub: cannot get latest release of $1"
  fi
}
json_tag() { grep -o '"tag_name": *"[^"]*"' | head -1 | sed 's/.*"\([^"]*\)"$/\1/'; }
json_date() { grep -o '"published_at": *"[^"]*"' | head -1 | sed 's/.*"\([^"]*\)"$/\1/' | cut -c1-10; }
json_urls() { grep -o '"browser_download_url": *"[^"]*"' | sed 's/.*"\(http[^"]*\)"$/\1/'; }
pick_asset() { # json-file include exclude -> url
  for u in $(json_urls < "$1"); do
    n=${u##*/}
    # shellcheck disable=SC2254
    case "$n" in $2) ;; *) continue ;; esac
    # shellcheck disable=SC2254
    if [ -n "${3:-}" ]; then case "$n" in $3) continue ;; esac; fi
    printf '%s\n' "$u"; return 0
  done
  die "no asset matching $2 in $(json_tag < "$1"): $(json_urls < "$1" | sed 's#.*/##' | tr '\n' ' ')"
}
pick_assets() { # json-file include exclude -> every matching url
  n=0
  for u in $(json_urls < "$1"); do
    a=${u##*/}
    # shellcheck disable=SC2254
    case "$a" in $2) ;; *) continue ;; esac
    # shellcheck disable=SC2254
    if [ -n "${3:-}" ]; then case "$a" in $3) continue ;; esac; fi
    printf '%s\n' "$u"; n=$((n + 1))
  done
  [ $n -gt 0 ] || die "no asset matching $2 in $(json_tag < "$1"): $(json_urls < "$1" | sed 's#.*/##' | tr '\n' ' ')"
}
download() { # url -> path of the downloaded file
  work; d=$(mktemp -d "$WORK/d.XXXX"); n=${1##*/}
  say "  downloading $n" >&2
  i=0   # GitHub's download servers sometimes answer with an odd error (e.g. 618) that curl --retry doesn't retry
  until fetch -o "$d/$n" "$1"; do
    i=$((i + 1)); [ $i -lt 4 ] || die "download failed: $1"
    say "  download failed, retrying in $((i * 5)) s" >&2; sleep $((i * 5))
  done
  printf '%s\n' "$d/$n"
}
extract() { # file -> dir
  x="${1%/*}/x"; mkdir -p "$x"
  case "$1" in
    *.zip) unzip -qo "$1" -d "$x" || die "could not unpack ${1##*/}" ;;
    *.tar.gz|*.tgz) tar -xzf "$1" -C "$x" || die "could not unpack ${1##*/}" ;;
    *) die "unknown archive ${1##*/}" ;;
  esac
  rm -rf "$x/__MACOSX"; find "$x" -name '._*' -type f -exec rm -f {} + 2>/dev/null || true   # macOS zip junk
  printf '%s\n' "$x"
}
merge() { mkdir -p "$2"; cp -a "$1/." "$2/"; }

# Install a CounterStrikeSharp plugin archive whatever its layout; prints the plugin folders it filled
# (';' between them). dllpattern may be empty for an add-on zip (no main-dll check then).
install_plugin_zip() { # root file dllpattern
  x=$(extract "$2"); css=$(cssdir "$1"); cg=$(csgo "$1"); fb=''
  addons=$(find "$x" -maxdepth 3 -type d -name addons | head -1)
  if [ -n "$addons" ]; then
    merge "$addons" "$cg/addons"
    [ -d "${addons%/*}/cfg" ] && merge "${addons%/*}/cfg" "$cg/cfg"
  else
    plugins=$(find "$x" -maxdepth 3 -type d -name plugins | head -1)
    if [ -n "$plugins" ]; then
      p=${plugins%/*}; merge "$p" "$css"
      if [ -d "$p/cfg" ]; then merge "$p/cfg" "$cg/cfg"; rm -rf "$css/cfg"; fi
    else
      dll=$(find "$x" -type f -name "${3:-*.dll}" | head -1); [ -n "$dll" ] || die "no plugin dll in ${2##*/}"
      dir=${dll%/*}
      if [ "$dir" = "$x" ]; then n=${dll##*/}; fb=${n%.dll}; merge "$x" "$css/plugins/$fb"
      else fb=${dir##*/}; merge "$dir" "$css/plugins/$fb"; fi
    fi
  fi
  if [ -n "$3" ]; then
    found=$(find "$css/plugins" -mindepth 2 -maxdepth 2 -type f -name "$3" 2>/dev/null | grep -v '/disabled/' | head -1)
    [ -n "$found" ] || die "installed, but $3 not found under plugins"
  fi
  # plugin folders = the folders directly under plugins/ in the archive (or the one made above)
  out=$(find "$x" -type d -path '*/plugins/*' | awk -F/ '{ for (i = 1; i < NF; i++) if ($i == "plugins") { print $(i + 1); break } }' |
        grep -v '^disabled$' | sort -u | paste -sd ';' -)
  printf '%s\n' "${out:-$fb}"
}

set_metamod() { # root on|off
  gi="$(csgo "$1")/gameinfo.gi"; [ -f "$gi" ] || die "gameinfo.gi not found - install the server first"
  if grep -Eq '^[[:space:]]*Game[[:space:]]+csgo/addons/metamod[[:space:]]*$' "$gi"; then has=1; else has=0; fi
  if [ "$2" = on ] && [ $has = 0 ]; then
    grep -Eq '^[[:space:]]*Game_LowViolence[[:space:]]+csgo_lv' "$gi" || die "gameinfo.gi: Game_LowViolence line not found; add 'Game csgo/addons/metamod' by hand"
    awk 'BEGIN{d=0} {print} (!d && $0 ~ /^[ \t]*Game_LowViolence[ \t]+csgo_lv/){print "\t\t\tGame\tcsgo/addons/metamod"; d=1}' "$gi" > "$gi.tmp" && mv "$gi.tmp" "$gi"
    say "Metamod enabled in gameinfo.gi"
  elif [ "$2" = off ] && [ $has = 1 ]; then
    grep -Ev '^[[:space:]]*Game[[:space:]]+csgo/addons/metamod[[:space:]]*$' "$gi" > "$gi.tmp" && mv "$gi.tmp" "$gi"
    say "Metamod disabled in gameinfo.gi (running without plugins)"
  else
    if [ "$2" = on ]; then say "Metamod already enabled"; else say "Metamod already disabled"; fi
  fi
}

# name|repo|tag (empty = latest)|include|exclude|dll|all (1 = every matching zip: K4-Arenas ships plugin, bots add-on, API)
PINS='MatchZy|shobhit-pathak/MatchZy|0.9.3|*.zip|*cssharp*|MatchZy.dll|0
Retakes|B3none/cs2-retakes|3.1.2|RetakesPlugin*.zip|*no-map-configs*|RetakesPlugin.dll|0
InstaDefuse|B3none/cs2-instadefuse|2.0.0|*.zip|*source*|*nstadefuse*.dll|0
Deathmatch|NockyCZ/CS2-Deathmatch||*.zip|*source*|Deathmatch.dll|1
K4Arenas|KitsuneLab-Development/K4-Arenas|2.0.8|*.zip|*source*|K4-Arenas.dll|1'
PLUGIN_KEYS='MatchZy Retakes InstaDefuse Deathmatch K4Arenas'
mode_plugins() { # mode -> plugins it runs (every other one goes to plugins/disabled)
  case "$1" in
    retakes) echo ' Retakes InstaDefuse ' ;;
    deathmatch) echo ' Deathmatch ' ;;
    arenas) echo ' K4Arenas ' ;;
    *) echo ' MatchZy ' ;;
  esac
}

install_plugins() {
  need curl tar unzip find
  [ -x "$1/game/bin/linuxsteamrt64/cs2" ] || [ -f "$1/game/bin/linuxsteamrt64/cs2" ] || die "No Linux CS2 server in $1 - run: cs2-server install"
  work
  say "Metamod:Source"
  mm=$(fetch 'https://mms.alliedmods.net/mmsdrop/2.0/mmsource-latest-linux' | tr -d '\r\n ')
  case "$mm" in mmsource-*-linux.tar.gz) ;; *) die "unexpected Metamod file name '$mm'" ;; esac
  f=$(download "https://mms.alliedmods.net/mmsdrop/2.0/$mm"); x=$(extract "$f")
  merge "$x/addons" "$(csgo "$1")/addons"
  state_set "$1" metamod "$mm"; say "  installed $mm"
  set_metamod "$1" on

  say "CounterStrikeSharp"
  j="$WORK/css.json"; gh_release roflmuffin/CounterStrikeSharp > "$j"
  u=$(pick_asset "$j" '*with-runtime*linux*.zip' '')
  f=$(download "$u"); x=$(extract "$f")
  ad=$(find "$x" -maxdepth 2 -type d -name addons | head -1); [ -n "$ad" ] || die "CounterStrikeSharp archive has no addons folder"
  merge "$ad" "$(csgo "$1")/addons"
  tag=$(json_tag < "$j"); state_set "$1" counterstrikesharp "$tag"; say "  installed $tag ($(json_date < "$j"))"
  mkdir -p "$(cssdir "$1")/plugins/disabled"

  printf '%s\n' "$PINS" | while IFS='|' read -r k repo tag inc exc dll all; do
    say "$k ${tag:-(latest)}"
    # one plugin failing must not stop the others (modes that need it then warn)
    if ! ( set -e
      for cur in $(state_get "$1" "$k.folder" | tr ';' ' '); do
        if [ -d "$(cssdir "$1")/plugins/disabled/$cur" ]; then
          rm -rf "$(cssdir "$1")/plugins/$cur"; mv "$(cssdir "$1")/plugins/disabled/$cur" "$(cssdir "$1")/plugins/$cur"
        fi
      done
      # set -e does nothing inside "if ! ( ... )", so each step that can fail ends the subshell itself
      j="$WORK/$k.json"; gh_release "$repo" "$tag" > "$j" || exit 1
      if [ "$all" = 1 ]; then urls=$(pick_assets "$j" "$inc" "$exc") || exit 1; else urls=$(pick_asset "$j" "$inc" "$exc") || exit 1; fi
      folders=''
      for u in $urls; do
        f=$(download "$u") || exit 1; x=$(extract "$f") || exit 1
        if [ "$all" = 1 ] && [ -z "$(find "$x" -type f -name "$dll" | head -1)" ]; then d=''; else d=$dll; fi
        got=$(install_plugin_zip "$1" "$f" "$d") || exit 1
        for fo in $(printf '%s' "$got" | tr ';' ' '); do
          case ";$folders;" in *";$fo;"*) ;; *) folders="${folders:+$folders;}$fo" ;; esac
        done
      done
      [ -n "$(find "$(cssdir "$1")/plugins" -mindepth 2 -maxdepth 2 -type f -name "$dll" | grep -v '/disabled/' | head -1)" ] || die "$dll not found after install"
      state_set "$1" "$k.folder" "$folders" || exit 1; state_set "$1" "$k" "$(json_tag < "$j")" || exit 1
      say "  installed $(json_tag < "$j") -> plugins/$(printf '%s' "$folders" | sed 's#;#, plugins/#g')"
    ); then say "  WARNING: $k not installed"; fi
  done
  rf=$(state_get "$1" Retakes.folder)
  if [ -n "$rf" ]; then
    mc=$(find "$(cssdir "$1")/plugins/$rf" -name '*.json' 2>/dev/null | sed 's#.*/##; s#\.json$##' | grep -E '^(de|cs)_' | tr '\n' ' ' || true)
    if [ -n "$mc" ]; then say "  Retakes map spawns: $mc"; else say "  WARNING: no Retakes map spawn configs found"; fi
  fi
  say "PLUGINS_OK"
}

set_mode() { # root mode
  css=$(cssdir "$1")
  [ -d "$css" ] || { say "Plugins not installed; mode $2 uses stock CS2 only"; return 0; }
  want=$(mode_plugins "$2")
  dis="$css/plugins/disabled"; mkdir -p "$dis"
  for k in $PLUGIN_KEYS; do
    folders=$(state_get "$1" "$k.folder" | tr ';' ' ')
    if [ -z "$folders" ]; then
      case "$want" in *" $k "*) say "  WARNING: $k not installed - run: cs2-server plugins" ;; esac
      continue
    fi
    ok=1
    for folder in $folders; do
      on="$css/plugins/$folder"; off="$dis/$folder"
      case "$want" in
        *" $k "*) if [ -d "$off" ]; then rm -rf "$on"; mv "$off" "$on"; fi; [ -d "$on" ] || ok=0 ;;
        *) if [ -d "$on" ]; then rm -rf "$off"; mv "$on" "$off"; fi ;;
      esac
    done
    case "$want" in
      *" $k "*) if [ $ok = 1 ]; then say "  $k enabled"; else say "  WARNING: $k not installed - run: cs2-server plugins"; fi ;;
      *) say "  $k disabled" ;;
    esac
  done
  say "MODE_OK $2"
}

check() {
  need curl
  inf="$(csgo "$1")/steam.inf"
  if [ -f "$inf" ]; then
    say "CS2 server build: $(grep -m1 '^PatchVersion=' "$inf" | cut -d= -f2 | tr -d '\r') ($(grep -m1 '^VersionDate=' "$inf" | cut -d= -f2 | tr -d '\r'))"
  else say "CS2 server not installed"; fi
  work; j="$WORK/css.json"
  if gh_release roflmuffin/CounterStrikeSharp > "$j" 2>/dev/null; then
    tag=$(json_tag < "$j"); inst=$(state_get "$1" counterstrikesharp)
    say "Latest CounterStrikeSharp: $tag ($(json_date < "$j")); installed: ${inst:-none}"
    if [ -n "$inst" ] && [ "$inst" != "$tag" ]; then say "UPDATE: CounterStrikeSharp $tag is available - run: cs2-server plugins"; fi
  else say "Could not check CounterStrikeSharp"; fi
  printf '%s\n' "$PINS" | while IFS='|' read -r k repo tag inc exc dll all; do
    if l=$(gh_release "$repo" '' 2>/dev/null | json_tag); then
      note=''; [ -n "$tag" ] && [ "${l#v}" != "$tag" ] && note="  (newer release $l exists; the tool pins $tag)"
      say "$k: installed $(state_get "$1" "$k"); latest $l$note"
    else say "$k: could not check"; fi
  done
}

steamcmd_get() { # dir
  need curl tar
  mkdir -p "$1"; work
  f=$(download 'https://steamcdn-a.akamaihd.net/client/installer/steamcmd_linux.tar.gz')
  tar -xzf "$f" -C "$1" || die "could not unpack steamcmd_linux.tar.gz"
  [ -f "$1/steamcmd.sh" ] || die "steamcmd.sh missing after unpacking"
  say "SteamCMD downloaded to $1"
}

resolve() { # text
  need curl
  first=$(printf '%s' "$1" | awk '{print $1}'); id=''; u=''
  case "$first" in
    7656[0-9]*) id=$first ;;
    *steamcommunity.com/profiles/*) id=$(printf '%s' "$first" | sed 's#.*/profiles/\([0-9]*\).*#\1#') ;;
    STEAM_[0-5]:[01]:*) y=$(printf '%s' "$first" | cut -d: -f2); z=$(printf '%s' "$first" | cut -d: -f3); id=$((76561197960265728 + z * 2 + y)) ;;
    \[U:1:*|U:1:*) n=$(printf '%s' "$first" | tr -d '[]' | cut -d: -f3); id=$((76561197960265728 + n)) ;;
    *steamcommunity.com/id/*) v=$(printf '%s' "$first" | sed 's#.*/id/\([^/?#]*\).*#\1#'); u="https://steamcommunity.com/id/$v/?xml=1" ;;
    *) u="https://steamcommunity.com/id/$first/?xml=1" ;;
  esac
  [ -n "$id" ] && u="https://steamcommunity.com/profiles/$id/?xml=1"
  x=$(fetch "$u" 2>/dev/null) || die "could not reach steamcommunity.com"
  sid=$(printf '%s' "$x" | grep -o '<steamID64>[0-9]*</steamID64>' | head -1 | sed 's/[^0-9]//g')
  [ -n "$sid" ] || { [ -n "$id" ] && sid=$id; } || true
  [ -n "$sid" ] || die "profile not found: $first"
  name=$(printf '%s' "$x" | grep -o '<steamID><!\[CDATA\[[^]]*\]\]></steamID>' | head -1 | sed 's/<steamID><!\[CDATA\[//; s/\]\]><\/steamID>//')
  printf '%s %s\n' "$sid" "${name:-$sid}"
}

a=${1:-}; [ $# -gt 0 ] && shift
case "$a" in
  steamcmd) steamcmd_get "$1" ;;
  install-plugins) install_plugins "$1" ;;
  set-mode) set_mode "$1" "$2" ;;
  metamod) set_metamod "$1" "$2" ;;
  check) check "$1" ;;
  resolve) resolve "$1" ;;
  *) die "unknown action '$a'" ;;
esac

#!/usr/bin/env python3
"""
Multi-source Game Save DB aggregator, canonical deduplicator, and official zh_cn enricher for SaveVault:
  a) mtkennerly/ludusavi-manifest (manifest.yaml, save-tagged Windows gameplay rules)
  b) dyang886/Game-Save-Manager upstream game save database (GitHub tree/release database.db,
     normalized {{p|...}} placeholders, pure-config/log/cache stripped, curated zh_CN harvested)
  c) Existing data/games_db.svdb (verified official zh_cn titles + BUILTIN_GAMES)
  d) Steam IStoreBrowseService/GetItems/v1 (schinese + CN) + Wikidata/zh.wikipedia (variant=zh-cn)
     for newly added Steam AppIDs lacking zh_cn and online-only/non-game filtering.
"""

import argparse
import concurrent.futures
import json
import os
import re
import sqlite3
import struct
from pathlib import Path
import tempfile
import time
import urllib.error
import urllib.parse
import urllib.request
import zlib

UA = "SaveVault-GameDbEnricher/1.3.1 (https://github.com/zybin7890/GameSaver)"

LUDUSAVI_MANIFEST_URL = "https://raw.githubusercontent.com/mtkennerly/ludusavi-manifest/master/data/manifest.yaml"
GSM_TREE_API_URL = "https://api.github.com/repos/dyang886/Game-Save-Manager/git/trees/HEAD?recursive=1"
GSM_LATEST_RELEASE_API_URL = "https://api.github.com/repos/dyang886/Game-Save-Manager/releases/latest"

CJK_RE = re.compile(r"[\u4e00-\u9fff]")
TM_RE = re.compile(r"[™®©]")
HTML_TAG_RE = re.compile(r"<[^>]+>")
WIKI_DISAMBIG_RE = re.compile(
    r"\s*(?:\(|（)(?:电子游戏|電子遊戲|游戏|遊戲|视频游戏|視頻遊戲|电脑游戏|電腦遊戲|网络游戏|系列|20\d\d年(?:电子)?游戏|19\d\d年(?:电子)?游戏)(?:\)|）)\s*$"
)
SEP_CHARS = set(" \t-/|:·\u3000–—：／｜")

VALID_SV_PLACEHOLDERS = {
    "game",
    "steam",
    "uplay",
    "ubisoftconnect",
    "uid",
    "username",
    "userprofile",
    "userprofile/documents",
    "userprofile/appdata/locallow",
    "appdata",
    "localappdata",
    "programfiles",
    "programfilesx86",
    "programdata",
    "public",
    "windir",
    "hkcu",
    "hklm",
    "wow64",
}

PLACEHOLDER_ALIASES = {
    "hkey_current_user": "hkcu",
    "hkey_local_machine": "hklm",
    "allusersprofile": "programdata",
    "userprofile/appdata/roaming": "appdata",
    "userprofile/appdata/local": "localappdata",
    "programfiles(x86)": "programfilesx86",
    "documents": "userprofile/documents",
    "locallow": "userprofile/appdata/locallow",
}

ENV_TOKEN_MAP = [
    ("%localappdata%low", "{{p|userprofile/appdata/locallow}}"),
    ("%localappdata%", "{{p|localappdata}}"),
    ("%appdata%", "{{p|appdata}}"),
    ("%userprofile%", "{{p|userprofile}}"),
    ("%programfiles(x86)%", "{{p|programfilesx86}}"),
    ("%programfiles%", "{{p|programfiles}}"),
    ("%programdata%", "{{p|programdata}}"),
    ("%allusersprofile%", "{{p|programdata}}"),
    ("%public%", "{{p|public}}"),
    ("%windir%", "{{p|windir}}"),
    ("%username%", "{{p|username}}"),
]

LUDU_TO_SV_MAP = [
    ("<winAppData>", "{{p|appdata}}"),
    ("<winLocalAppData>", "{{p|localappdata}}"),
    ("<winLocalAppDataLow>", "{{p|userprofile/appdata/locallow}}"),
    ("<winDocuments>", "{{p|userprofile/documents}}"),
    ("<winProgramData>", "{{p|programdata}}"),
    ("<winPublic>", "{{p|public}}"),
    ("<winDir>", "{{p|windir}}"),
    ("<home>", "{{p|userprofile}}"),
    ("<base>", "{{p|game}}"),
    ("<root>/savegames/", "{{p|uplay}}/savegames/"),
    ("<root>\\savegames\\", "{{p|uplay}}\\savegames\\"),
    ("<root>/userdata/", "{{p|steam}}/userdata/"),
    ("<root>\\userdata\\", "{{p|steam}}\\userdata\\"),
    ("<root>/steamapps/", "{{p|steam}}/steamapps/"),
    ("<root>\\steamapps\\", "{{p|steam}}\\steamapps\\"),
    ("<root>/<game>", "{{p|game}}"),
    ("<game>", "{{p|game}}"),
    ("<storeUserId>", "{{p|uid}}"),
    ("<osUserName>", "{{p|username}}"),
]

NON_SAVE_EXACT_NAMES = {
    s.lower()
    for s in (
        "steam_autocloud.vdf",
        "remotecache.vdf",
        "desktop.ini",
        "thumbs.db",
        ".ds_store",
        "lock",
        "gameusersettings.ini",
        "engine.ini",
        "input.ini",
        "game.ini",
        "scalability.ini",
        "hardware.ini",
        "deviceprofiles.ini",
        "runtimeoptions.ini",
        "usersettings.ini",
        "crashreportclient.ini",
        "graphic.ini",
        "graphics.ini",
        "gamesetting.ini",
        "configuration.ini",
        "environment.ini",
        "aco.ini",
        "config.ini",
        "settings.ini",
        "options.ini",
        "local_config.txt",
        "ServerManager_V2.sav",
        "voice_ban.dt",
        "voice_volume.dt",
        "user_convars.vcfg",
        "user_keys.vcfg",
        "cs2_user_convars.vcfg",
        "cs2_user_keys.vcfg",
        "socache.dt",
        "config.py",
        "local_config.ini",
        "GraphicsConfig.xml",
        "SetupTool.ini",
        "settings.sav",
        "options.sav",
        "generalsettings.sav",
        "networksettings.sav",
        "specialinputsettings.sav",
        "local_config.cfg",
        "info.displayconfig",
        "twitchconfig.txt",
        "local.cfg",
        "controlmappings.xml",
        "hardware_settings_config.xml",
        "gamerprofile.xml",
        "options.xml",
        "options.dso",
        "options.dsv",
        "settings.jkr",
        "settings.menu_state",
        "settings.coc",
        "benchmark.coc",
        "fallbacksettings.coc",
        "editor.coc",
        "enhancedinputusersettings.sav",
        "sharedgameusersettings.sav",
        "stellarbladesetting.sav",
        "pbzlocalsetting.sav",
        "pbzsharedsetting.sav",
        "rtssettings.sav",
        "cloudsettings.sav",
        "gameconfig.sav",
        "gameconfig.sav.bk",
        "gameconfig.sav.bka",
        ".userpurchasestelemetry",
    )
}

NON_SAVE_EXTS = (".log", ".dmp", ".mdmp", ".upipelinecache", ".tmp", ".temp", ".lock", ".lck", ".save.upload")

PURE_CONFIG_SUBSTRS = (
    "\\saved\\config",
    "\\config\\windows",
    "\\config\\wingdk",
    "\\crashreportclient",
    "\\crashes",
    "\\pbzcrashes",
    "\\logs\\",
    "\\.cache\\",
    "\\shadercache",
    "\\hardwaresettings",
)

PURE_CONFIG_SUFFIXES = (
    "\\config",
    "\\gameconfig",
    "\\settings",
    "\\preferences",
    "\\betapreferences",
    "\\logs",
    "\\.cache",
)

IGNORED_HELPER_EXE_SUBSTRS = (
    "unins",
    "crashreport",
    "crashhandler",
    "crashpad_handler",
    "crashsender",
    "_report.exe",
    "reporter.exe",
    "redist",
    "vcredist",
    "dxsetup",
    "directx",
    "dotnet",
    "easyanticheat",
    "battleye",
    "unitycrashhandler",
    "dowser.exe",
    "javaw.exe",
    "crs-handler",
    "crs-uploader",
    "start_protected_game.exe",
    "launcher.exe",
    "python.exe",
    "pythonw.exe",
    "node.exe",
    "unrealcefsubprocess",
    "cefsubprocess",
    "setup",
    "installer",
    "updater",
    "patcher",
    "benchmark",
    "config",
)


def fnv1a_32(s: str) -> int:
    h = 2166136261
    for b in s.encode("utf-8"):
        h ^= b
        h = (h * 16777619) & 0xFFFFFFFF
    return h


def has_cjk(s: str) -> bool:
    return bool(s and CJK_RE.search(s))


def clean_en_name(s: str) -> str:
    if not s:
        return ""
    return TM_RE.sub("", s).strip()


def normalize_title_key(s: str) -> str:
    if not s:
        return ""
    t = HTML_TAG_RE.sub("", s)
    t = TM_RE.sub("", t).lower()
    # '+' distinguishes releases such as N/N++ and Cave Story/Cave Story+.
    return "".join(c for c in t if c.isalnum() or c == "+")


def unwrap_pair(s: str, open_ch: str, close_ch: str) -> str:
    if len(s) > len(open_ch) + len(close_ch) and s.startswith(open_ch) and s.endswith(close_ch):
        inner = s[len(open_ch) : -len(close_ch)]
        if close_ch not in inner:
            return inner
    return s


def strip_sep_prefix(s: str) -> str:
    i = 0
    while i < len(s) and s[i] in SEP_CHARS:
        i += 1
    return s[i:]


def strip_sep_suffix(s: str) -> str:
    i = len(s)
    while i > 0 and s[i - 1] in SEP_CHARS:
        i -= 1
    return s[:i]


def clean_zh_official_name(zh: str, en: str = "") -> str:
    if not zh:
        return ""
    s = HTML_TAG_RE.sub("", zh)
    s = TM_RE.sub("", s).strip()
    s = WIKI_DISAMBIG_RE.sub("", s).strip()
    ebuf = clean_en_name(en)

    if ebuf and has_cjk(s):
        el = len(ebuf)
        if len(s) > el and s[:el].lower() == ebuf.lower():
            rest = strip_sep_prefix(s[el:])
            if has_cjk(rest):
                s = rest
        for op, cl in (("(", ")"), ("（", "）")):
            suf = f"{op}{ebuf}{cl}"
            if len(s) > len(suf) and s[-len(suf) :].lower() == suf.lower():
                cand = strip_sep_suffix(s[: -len(suf)])
                if has_cjk(cand):
                    s = cand
        if len(s) > el and s[-el:].lower() == ebuf.lower():
            cand = strip_sep_suffix(s[:-el])
            if has_cjk(cand):
                s = cand

    if has_cjk(s):
        for op, cl in (("《", "》"), ("（", "）"), ("(", ")")):
            s = unwrap_pair(s, op, cl)

    if len(s.encode("utf-8")) >= 256:
        # Some store names append several languages or a description.
        s = re.split(r"\s{2,}", s, maxsplit=1)[0].strip()
        if ebuf and s.lower().endswith(ebuf.lower()):
            s = s[:-len(ebuf)].strip()
        if len(s.encode("utf-8")) >= 256:
            return ""
    return s.strip()


def is_ignored_helper_exe(exe_name: str) -> bool:
    if not exe_name:
        return True
    bn = exe_name.replace("/", "\\").rsplit("\\", 1)[-1].strip().lower()
    if not bn.endswith(".exe"):
        return True
    return any(sub in bn for sub in IGNORED_HELPER_EXE_SUBSTRS)


def is_non_save_filename(path_or_name: str) -> bool:
    if not path_or_name:
        return False
    bn = path_or_name.replace("/", "\\").rsplit("\\", 1)[-1].lower()
    if not bn:
        return False
    if bn in NON_SAVE_EXACT_NAMES:
        return True
    if any(bn.endswith(ext) for ext in NON_SAVE_EXTS):
        return True
    return False


def is_pure_config_template(tpl: str) -> bool:
    if not tpl:
        return True
    norm = tpl.replace("/", "\\").rstrip("\\")
    if not norm:
        return True
    low = norm.lower()
    if any(sub in low for sub in PURE_CONFIG_SUBSTRS):
        return True
    if any(low.endswith(suf) for suf in PURE_CONFIG_SUFFIXES):
        return True
    return is_non_save_filename(norm)


def restore_placeholder_slashes(path: str) -> str:
    def repl(m: re.Match) -> str:
        return "{{" + m.group(1).replace("\\", "/") + "}}"

    return re.sub(r"\{\{([^}]+)\}\}", repl, path)


def normalize_win_outside_placeholders(path: str) -> str:
    parts = re.split(r"(\{\{[^}]+\}\})", path)
    out = []
    for idx, part in enumerate(parts):
        if idx % 2 == 1:
            out.append(part)
        else:
            p = part.replace("/", "\\")
            while "\\\\" in p:
                p = p.replace("\\\\", "\\")
            out.append(p)
    res = "".join(out)
    while "\\\\" in res:
        res = res.replace("\\\\", "\\")
    if len(res) > 3 and res.endswith("\\"):
        res = res.rstrip("\\")
    return res


def convert_and_validate_template(raw: str, is_reg: bool = False) -> str:
    if not raw:
        return ""
    s = raw.strip().replace("&amp;", "&")
    if not s:
        return ""

    # Unwrap simple PCGW {{file|...}} / {{folder|...}} / {{registry|...}} wrappers
    for prefix in ("{{file|", "{{folder|", "{{registry|", "{{code|"):
        if s.lower().startswith(prefix) and s.endswith("}}"):
            s = s[len(prefix) : -2].strip()

    # Fix triple-brace typo {{{p|uid}} -> {{p|uid}}
    s = re.sub(r"\{\{\{\s*(p|path)\s*\|", r"{{\1|", s, flags=re.IGNORECASE)

    s = s.replace("<root>)/userdata/", "<root>/userdata/").replace("<root>)\\userdata\\", "<root>\\userdata\\")
    s = s.replace("<root>/Steam/userdata/", "<root>/userdata/").replace("<root>\\Steam\\userdata\\", "<root>\\userdata\\")
    s = s.replace("{64bitSteamID}", "{{p|uid}}").replace("{random number sequence}", "*")
    # Convert Ludusavi <...> tokens case-insensitively
    for ludu, sv_tok in LUDU_TO_SV_MAP:
        pat = re.compile(re.escape(ludu), re.IGNORECASE)
        s = pat.sub(lambda _: sv_tok, s)

    # Convert %ENV% tokens case-insensitively
    for env_tok, sv_tok in ENV_TOKEN_MAP:
        pat = re.compile(re.escape(env_tok), re.IGNORECASE)
        s = pat.sub(lambda _: sv_tok, s)

    # Convert {{path|...}} or {{p | ...}} to canonical {{p|...}}
    def norm_ph(m: re.Match) -> str:
        kind = m.group(1).strip().lower()
        body = m.group(2).strip().strip("|").strip().replace("\\", "/")
        while "//" in body:
            body = body.replace("//", "/")
        body_low = body.lower()
        if kind in ("p", "path"):
            mapped = PLACEHOLDER_ALIASES.get(body_low, body_low)
            return f"{{{{p|{mapped}}}}}"
        return m.group(0)

    s = re.sub(r"\{\{\s*([a-zA-Z]+)\s*\|\s*([^}]+?)\s*\}\}", norm_ph, s)
    s = normalize_win_outside_placeholders(s)
    s = restore_placeholder_slashes(s)
    # Normalize alternate LocalLow spellings before comparing templates.
    s = re.sub(r"^\{\{p\|(?:localappdata|appdata)\}\}\\\.\.\\locallow\\", lambda _: "{{p|userprofile/appdata/locallow}}\\", s, flags=re.I)
    s = re.sub(r"^\{\{p\|localappdata\}\}low\\", lambda _: "{{p|userprofile/appdata/locallow}}\\", s, flags=re.I)
    s = re.sub(r"^\{\{p\|userprofile\}\}\\appdata\\locallow\\", lambda _: "{{p|userprofile/appdata/locallow}}\\", s, flags=re.I)
    s = re.sub(r"^\{\{p\|appdata\}\}locallow\\", lambda _: "{{p|userprofile/appdata/locallow}}\\", s, flags=re.I)
    s = re.sub(r"^\{\{p\|userprofile/documents\}\}\\\.\.\\", lambda _: "{{p|userprofile}}\\", s, flags=re.I)
    s = re.sub(r"^\{\{p\|game\}\}\\cfg\\\.\.\\", lambda _: "{{p|game}}\\", s, flags=re.I)
    if ".." in s.split("\\") or "\\library\\application support\\" in s.lower():
        return ""

    # Reject any unparsed HTML/wiki tags or unsupported {{...}} placeholders
    if "<" in s or ">" in s:
        return ""
    found_phs = re.findall(r"\{\{([^}]*)\}\}", s)
    for ph in found_phs:
        if not ph.startswith("p|") or ph[2:] not in VALID_SV_PLACEHOLDERS:
            return ""
    # Check for unbalanced braces
    stripped_phs = re.sub(r"\{\{p\|[a-z0-9/]+\}\}", "", s)
    if "{" in stripped_phs or "}" in stripped_phs:
        return ""

    if is_reg:
        # A registry path must name a specific key, not a root hive.
        if not re.match(r"^(?:hkey_(?:current_user|local_machine)|\{\{p\|(?:hkcu|hklm|wow64)\}\})\\.+", s, re.I):
            return ""
        s = re.sub(r"^\{\{p\|hkcu\}\}", "HKEY_CURRENT_USER", s)
        s = re.sub(r"^\{\{p\|hklm\}\}", "HKEY_LOCAL_MACHINE", s)
        s = re.sub(r"\\\{\{p\|wow64\}\}", lambda _: "\\WOW6432Node", s)
        if s.lower().endswith("\\software"):
            return ""
    else:
        # GSM's win array also contains free-form notes and registry references.
        root, _, rest = s.partition("\\")
        if not rest or not (re.fullmatch(r"[A-Za-z]:", root) or re.fullmatch(r"\{\{p\|[a-z0-9/]+\}\}", root)):
            return ""
        if root in ("{{p|uid}}", "{{p|username}}", "{{p|hkcu}}", "{{p|hklm}}", "{{p|wow64}}"):
            return ""
        if rest in ("*", "**", "*.*", ".", "{{p|uid}}") or ":" in rest:
            return ""

    return s


def plausible_gsm_save(tpl: str) -> bool:
    """GSM mixes settings with saves and has no save/config tags."""
    low = tpl.lower().rstrip("\\")
    leaf = low.rsplit("\\", 1)[-1]
    if leaf == "-userprefs.save" or any(token in leaf for token in ("config", "setting", "option", "preference", "graphic", "controlmap")):
        return False
    return (
        "save" in leaf
        or "progress" in leaf
        or leaf.endswith((".sav", ".sav.bak", ".rpgsave", ".rvdata2", ".rxdata", ".sol", ".ess"))
        or leaf in ("profiles", "profile", "userprofiles", "worlds", "wgs", "remote")
        or "\\savegames\\" in low
        or "\\savedata\\" in low
        or "\\saves\\" in low
        or "\\remote\\" in low
    )


def template_can_subsume_children(tpl: str, is_reg: bool = False) -> bool:
    if "*" in tpl or "?" in tpl:
        return False
    # Require at least one concrete segment beyond placeholder/drive/hive root
    rest = re.sub(r"^\{\{p\|[a-z0-9/]+\}\}\\?", "", tpl)
    if rest == tpl:
        # Drive or registry root
        parts = [p for p in tpl.split("\\") if p]
        min_parts = 3 if is_reg else 2
        return len(parts) >= min_parts
    return bool(rest and rest != "{{p|uid}}")


def prune_redundant_child_templates(tpls: list[str], is_reg: bool = False) -> list[str]:
    # Case-insensitive unique preserving order first
    uniq: list[str] = []
    seen: set[str] = set()
    for t in tpls:
        k = t.lower()
        if k not in seen:
            seen.add(k)
            uniq.append(t)
    if len(uniq) <= 1:
        return uniq

    out: list[str] = []
    for i, cand in enumerate(uniq):
        clow = cand.lower()
        subsumed = False
        for j, parent in enumerate(uniq):
            if i == j:
                continue
            if not template_can_subsume_children(parent, is_reg=is_reg):
                continue
            plow = parent.lower()
            if len(clow) > len(plow) and clow.startswith(plow + "\\"):
                subsumed = True
                break
        if not subsumed:
            out.append(cand)
    return out


def sanitize_entry_templates(e: dict) -> None:
    sid = e.get("steam_id", "")
    eid = e.get("id", "")
    title = e.get("title", "")
    cs2 = eid == "steam_949230" or sid == "949230" or title.lower() == "cities: skylines ii"
    fh6 = eid == "steam_2483190" or sid == "2483190"

    kept_win = []
    for raw in e.get("win_templates", []):
        tpl = convert_and_validate_template(raw, is_reg=False)
        if not tpl or is_pure_config_template(tpl) or (e.get("_gsm") and not plausible_gsm_save(tpl)):
            continue
        if cs2 and tpl.lower().endswith("\\colossal order\\cities skylines ii"):
            continue
        if fh6 and tpl.lower() == "{{p|localappdata}}\\forzahorizon6\\localstorage_shared":
            continue
        kept_win.append(tpl)

    if cs2:
        for extra in (
            "{{p|userprofile/appdata/locallow}}\\Colossal Order\\Cities Skylines II\\Saves",
            "{{p|userprofile/appdata/locallow}}\\Colossal Order\\Cities Skylines II\\Maps",
        ):
            kept_win.append(extra)

    kept_reg = []
    for raw in e.get("reg_templates", []):
        tpl = convert_and_validate_template(raw, is_reg=True)
        if tpl and (not e.get("_gsm") or plausible_gsm_save(tpl)):
            kept_reg.append(tpl)

    kept_exe = []
    seen_exe = set()
    for raw in e.get("exe_names", []):
        bn = raw.replace("/", "\\").rsplit("\\", 1)[-1].strip()
        if not bn or is_ignored_helper_exe(bn):
            continue
        low = bn.lower()
        if low not in seen_exe:
            seen_exe.add(low)
            kept_exe.append(bn)

    e["win_templates"] = prune_redundant_child_templates(kept_win, is_reg=False)
    e["reg_templates"] = prune_redundant_child_templates(kept_reg, is_reg=True)
    e["exe_names"] = kept_exe


def assign_canonical_id(e: dict) -> None:
    sid = (e.get("steam_id") or "").strip()
    gid = (e.get("gog_id") or "").strip()
    if sid:
        e["steam_id"] = sid
        e["id"] = f"steam_{sid}"
        if not e.get("platform") or e["platform"] in ("PC", "GOG"):
            e["platform"] = "Steam"
    elif gid:
        e["gog_id"] = gid
        e["id"] = f"gog_{gid}"
        if not e.get("platform") or e["platform"] == "PC":
            e["platform"] = "GOG"
    else:
        if not e.get("id"):
            e["id"] = f"pcgw_{fnv1a_32(e['title']):08x}"
        if not e.get("platform"):
            e["platform"] = "PC"
    if not e.get("install_folder"):
        e["install_folder"] = e["title"]


def is_online_or_nongame(item: dict) -> bool:
    tp = item.get("type", 0)
    if tp != 0:
        return True
    cats = item.get("categories") or {}
    pc = set(cats.get("supported_player_categoryids") or [])
    fc = set(cats.get("feature_categoryids") or [])
    has_sp = 2 in pc
    has_local = bool(pc & {24, 37, 39, 48})
    has_mmo = 20 in pc
    has_mp = bool(pc & {1, 20, 36, 38, 49})
    has_online_mp = bool(pc & {36, 38})
    has_cloud = 23 in fc
    has_iap = 35 in fc
    is_free = bool(item.get("is_free", False))

    if has_mp and not has_sp and not has_local:
        return True
    if has_mmo and not has_local:
        return True
    if is_free and has_online_mp and has_iap and not has_cloud and not has_local:
        return True
    return False


def read_svdb(path: str):
    with open(path, "rb") as f:
        magic = f.read(4)
        if magic != b"SVDB":
            raise ValueError("Invalid SVDB magic")
        ver, cnt = struct.unpack("<II", f.read(8))

        def rstr():
            (n,) = struct.unpack("<H", f.read(2))
            return f.read(n).decode("utf-8", errors="replace") if n else ""

        def rlist():
            (n,) = struct.unpack("<H", f.read(2))
            return [rstr() for _ in range(n)]

        entries = []
        for _ in range(cnt):
            entries.append(
                {
                    "id": rstr(),
                    "title": rstr(),
                    "zh_cn": rstr(),
                    "install_folder": rstr(),
                    "steam_id": rstr(),
                    "gog_id": rstr(),
                    "platform": rstr(),
                    "win_templates": rlist(),
                    "reg_templates": rlist(),
                    "exe_names": rlist(),
                }
            )
    return ver, entries


def write_svdb(path: str, entries: list):
    tmp = path + ".tmp"
    with open(tmp, "wb") as f:
        f.write(b"SVDB")
        f.write(struct.pack("<II", 1, len(entries)))

        def wstr(s: str):
            b = (s or "").encode("utf-8")[:65535]
            f.write(struct.pack("<H", len(b)))
            if b:
                f.write(b)

        def wlist(lst: list):
            lst = lst[:65535]
            f.write(struct.pack("<H", len(lst)))
            for s in lst:
                wstr(s)

        for e in entries:
            wstr(e["id"])
            wstr(e["title"])
            wstr(e["zh_cn"])
            wstr(e["install_folder"])
            wstr(e["steam_id"])
            wstr(e["gog_id"])
            wstr(e["platform"])
            wlist(e["win_templates"])
            wlist(e["reg_templates"])
            wlist(e["exe_names"])
    os.replace(tmp, path)


def http_get_bytes(url: str, headers: dict | None = None, timeout: int = 30, retries: int = 3) -> bytes | None:
    hdrs = {"User-Agent": UA}
    if headers:
        hdrs.update(headers)
    for attempt in range(retries):
        try:
            req = urllib.request.Request(url, headers=hdrs)
            with urllib.request.urlopen(req, timeout=timeout) as r:
                return r.read()
        except Exception:
            if attempt + 1 < retries:
                time.sleep(0.8 * (attempt + 1))
    return None


def http_get_json(url: str, timeout: int = 20, retries: int = 3):
    raw = http_get_bytes(url, headers={"Accept": "application/json"}, timeout=timeout, retries=retries)
    if raw is None:
        return None
    try:
        return json.loads(raw.decode("utf-8"))
    except Exception:
        return None


def unquote_yaml_key(s: str) -> str:
    s = s.strip()
    if len(s) >= 2 and s[0] == '"' and s[-1] == '"':
        inner = s[1:-1]
        out = []
        i = 0
        while i < len(inner):
            if inner[i] == "\\" and i + 1 < len(inner):
                i += 1
                ch = inner[i]
                if ch == "n":
                    out.append("\n")
                elif ch == "t":
                    out.append("\t")
                elif ch == "u" and i + 4 < len(inner):
                    try:
                        out.append(chr(int(inner[i + 1 : i + 5], 16)))
                        i += 4
                    except ValueError:
                        out.append(ch)
                else:
                    out.append(ch)
            else:
                out.append(inner[i])
            i += 1
        return "".join(out)
    if len(s) >= 2 and s[0] == "'" and s[-1] == "'":
        return s[1:-1].replace("''", "'")
    return s


def parse_ludusavi_manifest_yaml(yaml_text: str) -> tuple[int, list[dict]]:
    entries: list[dict] = []
    raw_games = 0
    curr = None
    sec = ""
    pending_path = ""
    pending_is_reg = False
    pending_is_launch = False
    pending_in_tags = False
    pending_saw_tags = False
    pending_has_save_tag = False
    pending_has_config_tag = False
    pending_has_os_when = False
    pending_win_ok = False

    def flush_pending():
        nonlocal pending_path, pending_is_reg, pending_is_launch, pending_in_tags
        nonlocal pending_saw_tags, pending_has_save_tag, pending_has_config_tag, pending_has_os_when, pending_win_ok
        if curr is not None and pending_path:
            os_ok = (not pending_has_os_when) or pending_win_ok
            if pending_is_launch:
                if os_ok:
                    curr["exe_names"].append(pending_path)
            else:
                tag_ok = pending_has_save_tag or (not pending_saw_tags and not pending_has_config_tag)
                if os_ok and tag_ok:
                    if pending_is_reg:
                        curr["reg_templates"].append(pending_path)
                    else:
                        curr["win_templates"].append(pending_path)
        pending_path = ""
        pending_is_reg = False
        pending_is_launch = False
        pending_in_tags = False
        pending_saw_tags = False
        pending_has_save_tag = False
        pending_has_config_tag = False
        pending_has_os_when = False
        pending_win_ok = False

    def flush_game():
        nonlocal curr
        flush_pending()
        if curr is not None and curr["title"]:
            sanitize_entry_templates(curr)
            if curr["win_templates"] or curr["reg_templates"]:
                assign_canonical_id(curr)
                entries.append(curr)
        curr = None

    for raw_line in yaml_text.splitlines():
        line = raw_line.rstrip("\r\n")
        if not line:
            continue
        stripped = line.lstrip(" ")
        if not stripped or stripped.startswith("#") or stripped.startswith("---"):
            continue
        indent = len(line) - len(stripped)

        if indent == 0:
            colon = stripped.rfind(":")
            if colon > 0 and stripped[colon + 1 :].strip() == "":
                flush_game()
                raw_games += 1
                title = clean_en_name(unquote_yaml_key(stripped[:colon]))
                curr = {
                    "id": "",
                    "title": title,
                    "zh_cn": "",
                    "install_folder": "",
                    "steam_id": "",
                    "gog_id": "",
                    "platform": "",
                    "win_templates": [],
                    "reg_templates": [],
                    "exe_names": [],
                }
                sec = ""
            continue

        if curr is None:
            continue

        if indent == 2:
            flush_pending()
            if stripped == "files:":
                sec = "files"
            elif stripped == "registry:":
                sec = "registry"
            elif stripped == "installDir:":
                sec = "installDir"
            elif stripped == "launch:":
                sec = "launch"
            elif stripped == "steam:":
                sec = "steam"
            elif stripped == "gog:":
                sec = "gog"
            else:
                sec = ""
            continue

        if indent == 4:
            flush_pending()
            if sec in ("files", "registry"):
                colon = stripped.rfind(":")
                if colon > 0:
                    pending_path = unquote_yaml_key(stripped[:colon])
                    pending_is_reg = sec == "registry"
                    if stripped[colon + 1 :].strip() == "{}":
                        flush_pending()
            elif sec == "installDir":
                colon = stripped.rfind(":")
                if colon > 0 and not curr["install_folder"]:
                    curr["install_folder"] = unquote_yaml_key(stripped[:colon])
            elif sec == "launch":
                colon = stripped.rfind(":")
                if colon > 0:
                    lp = unquote_yaml_key(stripped[:colon])
                    if lp.lower().endswith(".exe"):
                        pending_path = lp
                        pending_is_launch = True
                        if stripped[colon + 1 :].strip() == "{}":
                            flush_pending()
            elif sec == "steam" and stripped.startswith("id:"):
                val = stripped[3:].strip()
                if val.isdigit():
                    curr["steam_id"] = val
            elif sec == "gog" and stripped.startswith("id:"):
                val = stripped[3:].strip()
                if val.isdigit():
                    curr["gog_id"] = val
            continue

        if indent >= 6 and pending_path:
            if indent == 6:
                if sec in ("files", "registry") and stripped == "tags:":
                    pending_in_tags = True
                    pending_saw_tags = True
                    continue
                pending_in_tags = False
            if indent >= 8 and pending_in_tags:
                if stripped == "- save":
                    pending_has_save_tag = True
                elif stripped == "- config":
                    pending_has_config_tag = True
                continue
            if stripped.startswith("os:") or stripped.startswith("- os:") or " os:" in stripped:
                pending_has_os_when = True
                if "os: windows" in stripped:
                    pending_win_ok = True

    flush_game()
    return raw_games, entries


def fetch_gsm_entries() -> tuple[int, int, list[dict]]:
    # 1. Check GSM GitHub tree API (in case upstream commits direct JSON/YAML rule files)
    tree = http_get_json(GSM_TREE_API_URL, timeout=20, retries=2)
    if tree and isinstance(tree.get("tree"), list):
        for item in tree["tree"]:
            p = item.get("path", "")
            if p.endswith("database.db"):
                raw_db = http_get_bytes(
                    f"https://raw.githubusercontent.com/dyang886/Game-Save-Manager/HEAD/{urllib.parse.quote(p)}",
                    timeout=30,
                )
                if raw_db and raw_db.startswith(b"SQLite format 3"):
                    return parse_gsm_sqlite_bytes(raw_db)

    # 2. Fetch database/database.db from latest GSM Portable release ZIP via HTTP Range
    rel = http_get_json(GSM_LATEST_RELEASE_API_URL, timeout=20, retries=3)
    if not rel:
        raise RuntimeError("Failed to query GSM latest release metadata")
    zip_asset = next((a for a in rel.get("assets", []) if a.get("name", "").endswith(".zip")), None)
    if not zip_asset:
        raise RuntimeError("No portable .zip asset found in GSM latest release")

    zip_url = zip_asset["browser_download_url"]
    zip_size = int(zip_asset["size"])
    tail_len = min(131072, zip_size)
    tail = http_get_bytes(zip_url, headers={"Range": f"bytes={zip_size - tail_len}-{zip_size - 1}"}, timeout=30)
    if not tail:
        raise RuntimeError("Failed to fetch GSM release ZIP EOCD tail")

    eocd_pos = tail.rfind(b"PK\x05\x06")
    if eocd_pos < 0:
        raise RuntimeError("ZIP EOCD signature not found in GSM release asset")

    _, _, _, _, _, cd_size, cd_offset, _ = struct.unpack("<4sHHHHIIH", tail[eocd_pos : eocd_pos + 22])
    cd_data = http_get_bytes(zip_url, headers={"Range": f"bytes={cd_offset}-{cd_offset + cd_size - 1}"}, timeout=30)
    if not cd_data:
        raise RuntimeError("Failed to fetch GSM release ZIP central directory")

    pos = 0
    while pos + 46 <= len(cd_data):
        if cd_data[pos : pos + 4] != b"PK\x01\x02":
            break
        (_, _, _, _, method, _, _, _, comp_sz, uncomp_sz, fn_len, ex_len, cm_len, _, _, _, lfh_off) = struct.unpack(
            "<4sHHHHHHIIIHHHHHII", cd_data[pos : pos + 46]
        )
        fn = cd_data[pos + 46 : pos + 46 + fn_len].decode("utf-8", errors="replace")
        if uncomp_sz > 0 and fn.replace("\\", "/").lower().endswith("database/database.db"):
            blob = http_get_bytes(
                zip_url,
                headers={"Range": f"bytes={lfh_off}-{lfh_off + comp_sz + 512}"},
                timeout=45,
            )
            if not blob or blob[:4] != b"PK\x03\x04":
                raise RuntimeError("Failed to fetch GSM database.db slice")
            _, _, _, _, _, _, _, _, _, lfn_len, lex_len = struct.unpack("<4sHHHHHIIIHH", blob[:30])
            start = 30 + lfn_len + lex_len
            raw_comp = blob[start : start + comp_sz]
            db_bytes = zlib.decompress(raw_comp, -15) if method == 8 else raw_comp
            return parse_gsm_sqlite_bytes(db_bytes)
        pos += 46 + fn_len + ex_len + cm_len

    raise RuntimeError("database/database.db not found inside GSM release ZIP")


def parse_gsm_sqlite_bytes(db_bytes: bytes) -> tuple[int, int, list[dict]]:
    fd, tf = tempfile.mkstemp(prefix="sv_gsm_", suffix=".db")
    os.close(fd)
    try:
        with open(tf, "wb") as f:
            f.write(db_bytes)
        conn = sqlite3.connect(tf)
        cur = conn.cursor()
        rows = cur.execute(
            "SELECT title, wiki_page_id, install_folder, steam_id, gog_id, save_location, platform, zh_CN FROM games"
        ).fetchall()
        conn.close()
    finally:
        if os.path.exists(tf):
            os.remove(tf)

    raw_rows = len(rows)
    gsm_zh_count = 0
    entries: list[dict] = []

    for title, wiki_id, install_folder, steam_id, gog_id, save_loc_json, platform_json, zh_cn in rows:
        clean_title = clean_en_name(str(title or ""))
        if not clean_title:
            continue
        sid = str(steam_id).strip() if steam_id is not None and str(steam_id).strip().isdigit() else ""
        gid = str(gog_id).strip() if gog_id is not None and str(gog_id).strip().isdigit() else ""

        win_raw = []
        reg_raw = []
        if save_loc_json:
            try:
                sl = json.loads(save_loc_json)
                if isinstance(sl, dict):
                    win_raw = [x for x in (sl.get("win") or []) if isinstance(x, str)]
                    reg_raw = [x for x in (sl.get("reg") or []) if isinstance(x, str)]
            except Exception:
                pass

        plat = "PC"
        if sid:
            plat = "Steam"
        elif gid:
            plat = "GOG"
        elif platform_json:
            try:
                pl = json.loads(platform_json)
                if isinstance(pl, list) and pl:
                    plat = str(pl[0])
            except Exception:
                pass

        cleaned_zh = ""
        if zh_cn and has_cjk(str(zh_cn)) and sid != "304430":
            cand = clean_zh_official_name(str(zh_cn), clean_title)
            if has_cjk(cand):
                cleaned_zh = cand
                gsm_zh_count += 1

        entry = {
            "_supplement": True,
            "_gsm": True,
            "id": f"pcgw_{wiki_id}" if (not sid and not gid and wiki_id) else "",
            "title": clean_title,
            "zh_cn": cleaned_zh,
            "install_folder": str(install_folder or "").strip() or clean_title,
            "steam_id": sid,
            "gog_id": gid,
            "platform": plat,
            "win_templates": win_raw,
            "reg_templates": reg_raw,
            "exe_names": [],
            "_zh_tier": 2 if cleaned_zh else 0,  # 3=verified SVDB/BUILTIN/Steam, 2=curated GSM
        }
        sanitize_entry_templates(entry)
        # Keep title/ID metadata even when all of the untagged paths were rejected.
        assign_canonical_id(entry)
        entries.append(entry)

    return raw_rows, gsm_zh_count, entries


def load_builtin_games_from_c(repo_root: str) -> list[dict]:
    c_path = os.path.join(repo_root, "src", "core", "sv_gamedb.c")
    if not os.path.exists(c_path):
        raise FileNotFoundError(c_path)
    with open(c_path, "r", encoding="utf-8") as f:
        text = f.read()
    m = re.search(r"BUILTIN_GAMES\[\]\s*=\s*\{(.*?)\r?\n\};", text, re.DOTALL)
    if not m:
        raise ValueError("Could not locate BUILTIN_GAMES table")
    block = m.group(1)
    # Match quoted strings before braces: every path itself contains {{p|...}}.
    out = []
    for em in re.finditer(r'\{((?:"(?:\\.|[^"\\])*"|[^{}"])+)\}', block):
        tokens = re.findall(r'"(?:\\.|[^"\\])*"|nullptr|NULL', em.group(1))
        vals = [json.loads(t) if t.startswith('"') else "" for t in tokens]
        if len(vals) != 11:
            raise ValueError("Unexpected BUILTIN_GAMES initializer")
        eid, title, zh_cn, install_folder, steam_id, platform, w1, w2, r1, x1, x2 = vals[:11]
        entry = {
            "_supplement": True,
            "id": eid,
            "title": clean_en_name(title),
            "zh_cn": clean_zh_official_name(zh_cn, title) if has_cjk(zh_cn) else "",
            "install_folder": install_folder or title,
            "steam_id": steam_id,
            "gog_id": "",
            "platform": platform or ("Steam" if steam_id else "PC"),
            "win_templates": [w for w in (w1, w2) if w],
            "reg_templates": [r1] if r1 else [],
            "exe_names": [x for x in (x1, x2) if x],
            "_zh_tier": 3 if has_cjk(zh_cn) else 0,
        }
        sanitize_entry_templates(entry)
        if entry["win_templates"] or entry["reg_templates"]:
            assign_canonical_id(entry)
            out.append(entry)
    if not out:
        raise ValueError("No built-in save rules parsed")
    return out


def entries_conflict(a: dict, b: dict) -> bool:
    if a["steam_id"] and b["steam_id"] and a["steam_id"] != b["steam_id"]:
        return True
    if a["gog_id"] and b["gog_id"] and a["gog_id"] != b["gog_id"]:
        if not (a["steam_id"] and a["steam_id"] == b["steam_id"]):
            return True
    return False


def same_gog_game(a: dict, b: dict) -> bool:
    # A GOG bundle can contain several games with independent saves.
    def key(e: dict) -> str:
        return re.sub(r"gog(?:com)?$", "", normalize_title_key(e["title"]))

    return not entries_conflict(a, b) and key(a) == key(b)


def merge_into_canonical(dst: dict, src: dict) -> None:
    if not dst["steam_id"] and src["steam_id"]:
        dst["steam_id"] = src["steam_id"]
    if not dst["gog_id"] and src["gog_id"]:
        dst["gog_id"] = src["gog_id"]

    if not dst["title"] and src["title"]:
        dst["title"] = src["title"]

    src_tier = src.get("_zh_tier", 1 if has_cjk(src.get("zh_cn", "")) else 0)
    dst_tier = dst.get("_zh_tier", 1 if has_cjk(dst.get("zh_cn", "")) else 0)
    if not dst.get("steam_id") and dst["title"] == "Resident Evil 4":
        # Both older catalogs accidentally label the PC original as the 2023 remake.
        dst["zh_cn"] = "生化危机 4（原版）"
        dst["_zh_tier"] = 3
    elif dst.get("steam_id") == "304430":
        dst["zh_cn"] = ""
        dst["_zh_tier"] = 3
    elif has_cjk(src.get("zh_cn", "")) and (not has_cjk(dst.get("zh_cn", "")) or src_tier > dst_tier):
        dst["zh_cn"] = src["zh_cn"]
        dst["_zh_tier"] = src_tier

    if src.get("install_folder") and (
        not dst.get("install_folder")
        or (dst["install_folder"] == dst["title"] and src["install_folder"] != src["title"])
    ):
        dst["install_folder"] = src["install_folder"]

    for field in ("win_templates", "reg_templates"):
        for tpl in src[field]:
            # Do not widen a tagged file rule into an untagged parent directory.
            if src.get("_supplement") and any(t.lower().startswith(tpl.lower() + "\\") for t in dst[field]):
                continue
            dst[field].append(tpl)
    dst["exe_names"].extend(src.get("exe_names", []))
    assign_canonical_id(dst)
    sanitize_entry_templates(dst)


def deduplicate_canonical(sources_in_order: list[dict]) -> tuple[list[dict], int]:
    canonical: list[dict] = []
    by_steam: dict[str, int] = {}
    by_gog: dict[str, int] = {}
    by_norm_en: dict[str, list[int]] = {}
    merged_dups = 0

    def index_entry(idx: int, e: dict):
        if e["steam_id"]:
            by_steam.setdefault(e["steam_id"], idx)
        if e["gog_id"]:
            by_gog.setdefault(e["gog_id"], idx)
        nen = normalize_title_key(e["title"])
        if nen:
            lst = by_norm_en.setdefault(nen, [])
            if idx not in lst:
                lst.append(idx)

    for raw in sources_in_order:
        e = {
            "id": raw.get("id", ""),
            "title": clean_en_name(raw.get("title", "")),
            "zh_cn": raw.get("zh_cn", ""),
            "install_folder": raw.get("install_folder", ""),
            "steam_id": (raw.get("steam_id") or "").strip(),
            "gog_id": (raw.get("gog_id") or "").strip(),
            "platform": raw.get("platform", ""),
            "win_templates": list(raw.get("win_templates", [])),
            "reg_templates": list(raw.get("reg_templates", [])),
            "exe_names": list(raw.get("exe_names", [])),
            "_supplement": raw.get("_supplement", False),
            "_zh_tier": raw.get("_zh_tier", 1 if has_cjk(raw.get("zh_cn", "")) else 0),
        }
        if not e["title"]:
            continue
        sanitize_entry_templates(e)
        assign_canonical_id(e)

        hit_idx = -1
        # Priority 1: steam_id
        if e["steam_id"] and e["steam_id"] in by_steam:
            hit_idx = by_steam[e["steam_id"]]
        # Priority 2: gog_id
        if hit_idx < 0 and e["gog_id"] and e["gog_id"] in by_gog:
            cand_idx = by_gog[e["gog_id"]]
            if same_gog_game(canonical[cand_idx], e):
                hit_idx = cand_idx
        # Priority 3: normalized English title
        if hit_idx < 0:
            nen = normalize_title_key(e["title"])
            if nen and nen in by_norm_en:
                for cand_idx in by_norm_en[nen]:
                    if not entries_conflict(canonical[cand_idx], e):
                        hit_idx = cand_idx
                        break
        # Translated names are display metadata. Originals and remakes often share them.
        if hit_idx >= 0:
            merge_into_canonical(canonical[hit_idx], e)
            index_entry(hit_idx, canonical[hit_idx])
            merged_dups += 1
        elif e["win_templates"] or e["reg_templates"]:
            new_idx = len(canonical)
            canonical.append(e)
            index_entry(new_idx, e)

    return canonical, merged_dups


def fetch_steam_batch(appids: list[int]) -> dict[int, dict]:
    payload = json.dumps(
        {
            "ids": [{"appid": a} for a in appids],
            "context": {"language": "schinese", "country_code": "CN"},
            "data_request": {"include_basic_info": True},
        },
        separators=(",", ":"),
    )
    url = "https://api.steampowered.com/IStoreBrowseService/GetItems/v1/?input_json=" + urllib.parse.quote(payload)
    d = http_get_json(url, timeout=20, retries=3)
    out = {}
    if d:
        for it in d.get("response", {}).get("store_items", []):
            aid = it.get("appid")
            if aid is not None:
                out[int(aid)] = it
    return out


def fetch_wikidata_batch(appids: list[str]) -> dict[str, dict]:
    vals = " ".join(f'"{a}"' for a in appids)
    q = (
        "SELECT ?appid ?zhcn ?zhhans ?zhwiki WHERE { "
        f"VALUES ?appid {{ {vals} }} "
        "?item wdt:P1733 ?appid . "
        'OPTIONAL { ?item rdfs:label ?zhcn FILTER(LANG(?zhcn)="zh-cn") } '
        'OPTIONAL { ?item rdfs:label ?zhhans FILTER(LANG(?zhhans)="zh-hans") } '
        "OPTIONAL { ?sitelink schema:about ?item ; schema:isPartOf <https://zh.wikipedia.org/> ; schema:name ?zhwiki } "
        "}"
    )
    url = "https://query.wikidata.org/sparql?format=json&query=" + urllib.parse.quote(q)
    d = http_get_json(url, timeout=30, retries=3)
    out = {}
    if not d:
        return out
    for b in d.get("results", {}).get("bindings", []):
        aid = b.get("appid", {}).get("value", "")
        if not aid:
            continue
        cur = out.setdefault(aid, {"zhcn": "", "zhhans": "", "zhwiki": ""})
        for k in ("zhcn", "zhhans", "zhwiki"):
            v = b.get(k, {}).get("value", "")
            if v and not cur[k]:
                cur[k] = v
    return out


def fetch_zhwiki_displaytitle(page: str) -> str:
    url = (
        "https://zh.wikipedia.org/w/api.php?action=parse&format=json&prop=displaytitle&variant=zh-cn&page="
        + urllib.parse.quote(page)
    )
    d = http_get_json(url, timeout=15, retries=2)
    if not d:
        return ""
    dt = d.get("parse", {}).get("displaytitle", "")
    if not dt:
        return ""
    return clean_zh_official_name(dt, "")


def main():
    repo_root = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("svdb", nargs="?", default=os.path.join(repo_root, "data", "games_db.svdb"))
    parser.add_argument("--offline", type=Path, metavar="DIR",
                        help="Read manifest.yaml, database.db and metadata.json (excluded Steam IDs + zh_cn by ID) from DIR")
    args = parser.parse_args()
    svdb_path = args.svdb
    offline = args.offline

    # Source C: Existing SVDB + BUILTIN_GAMES
    existing_entries = []
    existing_steam_ids = set()
    if os.path.exists(svdb_path):
        ver, existing_entries = read_svdb(svdb_path)
        for e in existing_entries:
            if e["steam_id"].isdigit():
                existing_steam_ids.add(e["steam_id"])
            if has_cjk(e["zh_cn"]):
                e["zh_cn"] = clean_zh_official_name(e["zh_cn"], e["title"])
                e["_zh_tier"] = 3
            else:
                e["_zh_tier"] = 0
        existing_zh = sum(1 for e in existing_entries if has_cjk(e["zh_cn"]))
        print(f"Source [Existing SVDB]: ver={ver}, entries={len(existing_entries)}, verified_zh_cn={existing_zh}", flush=True)
    else:
        existing_zh = 0
        print("Source [Existing SVDB]: none found, starting fresh", flush=True)

    builtin_entries = load_builtin_games_from_c(repo_root)
    print(f"Source [BUILTIN_GAMES]: entries={len(builtin_entries)}", flush=True)

    # Source A: Ludusavi manifest.yaml
    yaml_bytes = (offline / "manifest.yaml").read_bytes() if offline else http_get_bytes(LUDUSAVI_MANIFEST_URL, timeout=60, retries=3)
    if not yaml_bytes:
        raise RuntimeError("Failed to download Ludusavi manifest.yaml")
    ludu_raw_cnt, ludu_entries = parse_ludusavi_manifest_yaml(yaml_bytes.decode("utf-8", errors="replace"))
    print(f"Source [Ludusavi]: raw_games={ludu_raw_cnt}, pure_save_win_games={len(ludu_entries)}", flush=True)

    # Source B: dyang886/Game-Save-Manager upstream database
    gsm_raw_cnt, gsm_raw_zh, gsm_entries = (
        parse_gsm_sqlite_bytes((offline / "database.db").read_bytes()) if offline else fetch_gsm_entries()
    )
    if not ludu_entries or not gsm_entries:
        raise RuntimeError("Empty upstream database; refusing to overwrite existing SVDB")
    gsm_valid_zh = sum(1 for e in gsm_entries if has_cjk(e["zh_cn"]))
    gsm_save_count = sum(bool(e["win_templates"] or e["reg_templates"]) for e in gsm_entries)
    print(
        f"Source [GSM]: raw_rows={gsm_raw_cnt} (raw_zh_CN={gsm_raw_zh}), "
        f"save_candidates={gsm_save_count} (titles_with_zh_CN={gsm_valid_zh})",
        flush=True,
    )

    # Aggregate in deterministic priority order:
    # 1. Ludusavi (broadest save-tagged rule base)
    # 2. Existing SVDB + built-ins (priority names and verified additional paths)
    # 3. GSM (additional games, path candidates, IDs and curated names)
    combined_input = ludu_entries + existing_entries + builtin_entries + gsm_entries
    total_before_dedup = len(combined_input)
    deduped, merged_dups = deduplicate_canonical(combined_input)
    print(
        f"Canonical Deduplication: input_records={total_before_dedup}, "
        f"merged_duplicates={merged_dups}, unique_games={len(deduped)}",
        flush=True,
    )

    # Query Steam IStoreBrowseService for all Steam AppIDs (filters online-only/non-game across all sources
    # and fills official schinese store titles for any newly added AppIDs)
    steam_ids = sorted({int(e["steam_id"]) for e in deduped if e["steam_id"].isdigit()})
    # Keep online-only IDs available to the Steam userdata scanner before the first network fetch.
    # Battlefield 2042 is absent from recent manifests, but can still have an old local PROFSAVE.
    # TTT Classic has online/LAN PvP only and its shared paths include voice preferences.
    excluded = {"1517290", "4570530"}
    exclude_file = Path(svdb_path).with_name("steam_excluded.inc")
    cached_zh = {}
    steam_meta = {}
    if offline:
        metadata = json.loads((offline / "metadata.json").read_text(encoding="utf-8"))
        excluded.update(str(sid) for sid in metadata["excluded"])
        cached_zh = metadata["zh_cn"]
    else:
        print(f"Steam Enrichment: Querying IStoreBrowseService for {len(steam_ids)} Steam AppIDs...", flush=True)
        batches = [steam_ids[i : i + 100] for i in range(0, len(steam_ids), 100)]
        done = 0
        with concurrent.futures.ThreadPoolExecutor(max_workers=8) as ex:
            futs = [ex.submit(fetch_steam_batch, b) for b in batches]
            for f in concurrent.futures.as_completed(futs):
                steam_meta.update(f.result())
                done += 1
                if done % 50 == 0 or done == len(batches):
                    print(f"  Steam batches: {done}/{len(batches)} (meta={len(steam_meta)})", flush=True)

    if not offline:
        if exclude_file.is_file():
            previous = re.findall(r'^"([0-9]+)",$', exclude_file.read_text(encoding="ascii"), re.M)
            excluded.update(sid for sid in previous if int(sid) not in steam_meta)
        excluded.update(str(sid) for sid, item in steam_meta.items() if is_online_or_nongame(item))
    if not all(re.fullmatch(r"[0-9]{1,10}", sid) for sid in excluded):
        raise ValueError("Invalid Steam AppID in exclusion list")

    kept: list[dict] = []
    removed_online = 0
    newly_enriched_steam_zh = 0
    need_wd_new_ids: set[str] = set()

    for e in deduped:
        sid = e["steam_id"]
        if sid.isdigit():
            it = steam_meta.get(int(sid))
            if sid in excluded:
                removed_online += 1
                continue
            sname = it.get("name", "") if it else cached_zh.get(sid, "")
            if has_cjk(sname):
                cleaned = clean_zh_official_name(sname, e["title"])
                if has_cjk(cleaned):
                    if not has_cjk(e["zh_cn"]):
                        newly_enriched_steam_zh += 1
                    e["zh_cn"] = cleaned
                    e["_zh_tier"] = 3
            if not has_cjk(e["zh_cn"]) and sid not in existing_steam_ids:
                need_wd_new_ids.add(sid)
        kept.append(e)

    # Optional Wikidata + zh.wikipedia NoteTA pass for newly added Steam AppIDs still lacking zh_cn
    wd_zh_added = 0
    if need_wd_new_ids and not offline:
        wd_ids = sorted(need_wd_new_ids)
        wd_batches = [wd_ids[i : i + 150] for i in range(0, len(wd_ids), 150)]
        print(f"Wikidata Pass (new AppIDs lacking zh_cn): {len(wd_ids)} AppIDs ({len(wd_batches)} batches)...", flush=True)
        wd_meta: dict[str, dict] = {}
        with concurrent.futures.ThreadPoolExecutor(max_workers=3) as ex:
            for f in concurrent.futures.as_completed([ex.submit(fetch_wikidata_batch, b) for b in wd_batches]):
                wd_meta.update(f.result())

        wiki_pages = sorted({v["zhwiki"] for v in wd_meta.values() if v.get("zhwiki")})
        wiki_zhcn: dict[str, str] = {}
        if wiki_pages:
            with concurrent.futures.ThreadPoolExecutor(max_workers=8) as ex:
                fut_map = {ex.submit(fetch_zhwiki_displaytitle, p): p for p in wiki_pages}
                for f in concurrent.futures.as_completed(fut_map):
                    res = f.result()
                    if res:
                        wiki_zhcn[fut_map[f]] = res

        for e in kept:
            if has_cjk(e["zh_cn"]) or e["steam_id"] not in wd_meta:
                continue
            wm = wd_meta[e["steam_id"]]
            cand = ""
            page = wm.get("zhwiki", "")
            if page and page in wiki_zhcn and has_cjk(wiki_zhcn[page]):
                cand = clean_zh_official_name(wiki_zhcn[page], e["title"])
            elif has_cjk(wm.get("zhcn", "")):
                cand = clean_zh_official_name(wm["zhcn"], e["title"])
            elif has_cjk(wm.get("zhhans", "")):
                cand = clean_zh_official_name(wm["zhhans"], e["title"])
            if has_cjk(cand):
                e["zh_cn"] = cand
                wd_zh_added += 1

    final_entries = kept
    merged_dups_total = merged_dups

    # Assign GOG bundle members in stable order, regardless of source or SQL row order.
    final_entries.sort(key=lambda x: (x["title"].lower(), x["id"]))
    used_ids: set[str] = set()
    for e in final_entries:
        assign_canonical_id(e)
        if not e["steam_id"] and (not e["gog_id"] or e["id"] in used_ids):
            base_id = f"pcgw_{fnv1a_32(e['title']):08x}"
            cid = base_id
            salt = 2
            while cid in used_ids:
                cid = f"{base_id}_{salt}"
                salt += 1
            e["id"] = cid
        used_ids.add(e["id"])

    if not final_entries:
        raise RuntimeError("No games after filtering; refusing to overwrite existing SVDB")
    stage = svdb_path + ".verify"
    write_svdb(stage, final_entries)
    v_check, verify_entries = read_svdb(stage)
    if v_check != 1 or len(verify_entries) != len(final_entries):
        raise RuntimeError("SVDB read_svdb integrity check failed!")

    # Verify zero duplicate canonical IDs or steam_ids
    seen_ids = set()
    seen_sids = set()
    for e in verify_entries:
        if e["id"] in seen_ids:
            raise RuntimeError(f"Duplicate canonical id in SVDB: {e['id']}")
        seen_ids.add(e["id"])
        if e["steam_id"]:
            if e["steam_id"] in seen_sids:
                raise RuntimeError(f"Duplicate steam_id in SVDB: {e['steam_id']}")
            seen_sids.add(e["steam_id"])

    exclusions = "// Generated by tools/enrich_gamedb.py, sorted for strcmp.\n"
    exclusions += "".join(f'"{sid}",\n' for sid in sorted(excluded))
    exclude_stage = exclude_file.with_suffix(".inc.verify")
    exclude_stage.write_text(exclusions, encoding="ascii", newline="\n")
    os.replace(stage, svdb_path)
    os.replace(exclude_stage, exclude_file)
    final_zh = sum(1 for e in verify_entries if has_cjk(e["zh_cn"]))
    print(
        f"=== MULTI-SOURCE SVDB SUMMARY ===\n"
        f"  Ludusavi pure-save games : {len(ludu_entries)} (from {ludu_raw_cnt} raw)\n"
        f"  GSM save candidates      : {gsm_save_count} (from {gsm_raw_cnt} raw, {gsm_valid_zh} zh_CN)\n"
        f"  Existing SVDB + Builtin  : {len(existing_entries)} + {len(builtin_entries)} ({existing_zh} verified zh_cn)\n"
        f"  Merged duplicate records : {merged_dups_total}\n"
        f"  Filtered online/non-game : {removed_online}\n"
        f"  Final unique games       : {len(verify_entries)} (read_svdb ver={v_check} verified OK)\n"
        f"  Final zh_cn titles       : {final_zh} (+{newly_enriched_steam_zh} new store/cache zh, +{wd_zh_added} new Wikidata zh)\n"
        f"  Output                   : {svdb_path} ({os.path.getsize(svdb_path)} bytes)",
        flush=True,
    )


if __name__ == "__main__":
    main()

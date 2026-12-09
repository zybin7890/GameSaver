#!/usr/bin/env python3
"""
Enrich SaveVault's data/games_db.svdb from authoritative official sources:
  1. Steam IStoreBrowseService/GetItems/v1 (schinese + CN):
     - Filters out non-games (type != 0) and online-only/MMO/F2P-live-service games
     - Extracts official Simplified Chinese store titles (cleaned of bilingual duplication & ™/®/©)
  2. Wikidata SPARQL (P1733 Steam AppID) + zh.wikipedia.org (action=parse&prop=displaytitle&variant=zh-cn):
     - Supplies official Mainland China Simplified Chinese titles when Steam's store listing is English-only
     - Never uses machine translation.
"""

import concurrent.futures
import json
import os
import re
import struct
import sys
import time
import urllib.error
import urllib.parse
import urllib.request

UA = "SaveVault-GameDbEnricher/1.1.0 (https://github.com/SaveVault)"

CJK_RE = re.compile(r"[\u4e00-\u9fff]")
TM_RE = re.compile(r"[™®©]")
HTML_TAG_RE = re.compile(r"<[^>]+>")
WIKI_DISAMBIG_RE = re.compile(
    r"\s*(?:\(|（)(?:电子游戏|電子遊戲|游戏|遊戲|视频游戏|視頻遊戲|电脑游戏|電腦遊戲|网络游戏|系列|20\d\d年(?:电子)?游戏|19\d\d年(?:电子)?游戏)(?:\)|）)\s*$"
)
SEP_CHARS = set(" \t-/|:·\u3000–—：／｜")


def has_cjk(s: str) -> bool:
    return bool(s and CJK_RE.search(s))


def clean_en_name(s: str) -> str:
    if not s:
        return ""
    return TM_RE.sub("", s).strip()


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
        # Prefix: "<EN> <ZH>" / "<EN>：<ZH>" / "<EN> (<ZH>)"
        if len(s) > el and s[:el].lower() == ebuf.lower():
            rest = strip_sep_prefix(s[el:])
            if has_cjk(rest):
                s = rest
        # Parenthesized suffix: "<ZH> (<EN>)" or "<ZH>（<EN>）"
        for op, cl in (("(", ")"), ("（", "）")):
            suf = f"{op}{ebuf}{cl}"
            if len(s) > len(suf) and s[-len(suf) :].lower() == suf.lower():
                cand = strip_sep_suffix(s[: -len(suf)])
                if has_cjk(cand):
                    s = cand
        # Bare suffix: "<ZH> <EN>" or "<ZH> - <EN>"
        if len(s) > el and s[-el:].lower() == ebuf.lower():
            cand = strip_sep_suffix(s[:-el])
            if has_cjk(cand):
                s = cand

    if has_cjk(s):
        for op, cl in (("《", "》"), ("（", "）"), ("(", ")")):
            s = unwrap_pair(s, op, cl)

    return s.strip()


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


def http_get_json(url: str, timeout: int = 20, retries: int = 3):
    for attempt in range(retries):
        try:
            req = urllib.request.Request(url, headers={"User-Agent": UA, "Accept": "application/json"})
            with urllib.request.urlopen(req, timeout=timeout) as r:
                return json.loads(r.read().decode("utf-8"))
        except Exception:
            if attempt + 1 < retries:
                time.sleep(0.8 * (attempt + 1))
    return None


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


def fetch_wikidata_all_steam_zh() -> dict[str, dict]:
    """Fetch ALL Wikidata items with Steam AppID (P1733) and zh-cn / zh-hans / zhwiki in one query."""
    # Querying by batches of appids is more reliable than an unbounded query on WDQS.
    return {}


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
    svdb_path = sys.argv[1] if len(sys.argv) > 1 else r"C:\Users\zyb\.gemini\antigravity\scratch\SaveVault\data\games_db.svdb"
    ver, entries = read_svdb(svdb_path)
    print(f"Loaded {len(entries)} entries (ver={ver}) from {svdb_path}", flush=True)

    # 1. Collect all numeric Steam AppIDs
    steam_ids = sorted({int(e["steam_id"]) for e in entries if e["steam_id"].isdigit()})
    print(f"Step 1: Querying Steam IStoreBrowseService for {len(steam_ids)} Steam AppIDs...", flush=True)
    steam_meta: dict[int, dict] = {}
    batches = [steam_ids[i : i + 100] for i in range(0, len(steam_ids), 100)]
    done = 0
    with concurrent.futures.ThreadPoolExecutor(max_workers=8) as ex:
        futs = [ex.submit(fetch_steam_batch, b) for b in batches]
        for f in concurrent.futures.as_completed(futs):
            steam_meta.update(f.result())
            done += 1
            if done % 40 == 0 or done == len(batches):
                print(f"  Steam batches: {done}/{len(batches)} (meta={len(steam_meta)})", flush=True)

    # Classify online/non-game & apply Steam schinese names
    kept = []
    removed_online = 0
    steam_zh_count = 0
    need_wd_ids = set()

    for e in entries:
        e["title"] = clean_en_name(e["title"])
        sid = e["steam_id"]
        if sid.isdigit():
            it = steam_meta.get(int(sid))
            if it:
                if is_online_or_nongame(it):
                    removed_online += 1
                    continue
                sname = it.get("name", "")
                if has_cjk(sname):
                    cleaned = clean_zh_official_name(sname, e["title"])
                    if has_cjk(cleaned):
                        e["zh_cn"] = cleaned
                        steam_zh_count += 1
                if not has_cjk(e["zh_cn"]):
                    need_wd_ids.add(sid)
        else:
            if e["zh_cn"] and has_cjk(e["zh_cn"]):
                e["zh_cn"] = clean_zh_official_name(e["zh_cn"], e["title"])
        kept.append(e)

    print(
        f"After Steam pass: kept={len(kept)}, removed_online_or_nongame={removed_online}, "
        f"steam_zh={steam_zh_count}, need_wikidata={len(need_wd_ids)}",
        flush=True,
    )

    # 2. Query Wikidata SPARQL in batches of 150 for Steam AppIDs still lacking CJK zh_cn
    wd_ids = sorted(need_wd_ids)
    wd_batches = [wd_ids[i : i + 150] for i in range(0, len(wd_ids), 150)]
    wd_meta: dict[str, dict] = {}
    print(f"Step 2: Querying Wikidata SPARQL for {len(wd_ids)} AppIDs ({len(wd_batches)} batches)...", flush=True)
    done = 0
    with concurrent.futures.ThreadPoolExecutor(max_workers=3) as ex:
        futs = [ex.submit(fetch_wikidata_batch, b) for b in wd_batches]
        for f in concurrent.futures.as_completed(futs):
            wd_meta.update(f.result())
            done += 1
            if done % 15 == 0 or done == len(wd_batches):
                print(f"  Wikidata batches: {done}/{len(wd_batches)} (matched={len(wd_meta)})", flush=True)

    # 3. For Wikidata entries that have zhwiki, resolve official Mainland China displaytitle via zh.wikipedia
    wiki_pages_needed = sorted(
        {
            v["zhwiki"]
            for v in wd_meta.values()
            if v.get("zhwiki")
        }
    )
    print(f"Step 3: Resolving {len(wiki_pages_needed)} zh.wikipedia NoteTA zh-cn official titles...", flush=True)
    wiki_zhcn: dict[str, str] = {}
    done = 0
    with concurrent.futures.ThreadPoolExecutor(max_workers=8) as ex:
        fut_map = {ex.submit(fetch_zhwiki_displaytitle, p): p for p in wiki_pages_needed}
        for f in concurrent.futures.as_completed(fut_map):
            p = fut_map[f]
            res = f.result()
            if res:
                wiki_zhcn[p] = res
            done += 1
            if done % 100 == 0 or done == len(wiki_pages_needed):
                print(f"  zh.wikipedia: {done}/{len(wiki_pages_needed)} (resolved={len(wiki_zhcn)})", flush=True)

    wd_zh_count = 0
    for e in kept:
        if has_cjk(e["zh_cn"]):
            continue
        sid = e["steam_id"]
        if sid not in wd_meta:
            continue
        wm = wd_meta[sid]
        cand = ""
        zhwiki_page = wm.get("zhwiki", "")
        if zhwiki_page and zhwiki_page in wiki_zhcn:
            wt = wiki_zhcn[zhwiki_page]
            if has_cjk(wt):
                cand = clean_zh_official_name(wt, e["title"])
            # If zh.wikipedia returned a non-CJK displaytitle (e.g. "Inside"), trust it.
        elif has_cjk(wm.get("zhcn", "")):
            cand = clean_zh_official_name(wm["zhcn"], e["title"])
        elif has_cjk(wm.get("zhhans", "")):
            cand = clean_zh_official_name(wm["zhhans"], e["title"])
        if has_cjk(cand):
            e["zh_cn"] = cand
            wd_zh_count += 1

    total_zh = sum(1 for e in kept if has_cjk(e["zh_cn"]))
    print(f"Final DB: entries={len(kept)}, total_zh_cn={total_zh} (steam={steam_zh_count}, wikidata/zhwiki={wd_zh_count})", flush=True)

    write_svdb(svdb_path, kept)
    print(f"Saved enriched SVDB to {svdb_path}", flush=True)


if __name__ == "__main__":
    main()

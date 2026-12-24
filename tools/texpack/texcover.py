"""Texture pack coverage, offline: which texture keys the extractor sees, before and after a change,
and how many of the keys a game dump asked for are among them.

    kz_texextract <game> <dir-before> --keys --no-patches
    kz_texextract <game> <dir-after> --keys
    python -I texcover.py <dir-before>/keys.txt <dir-after>/keys.txt --game dumpkeys.txt [--game ...]
        [--missing missing.txt] [--out report.md]

--game takes a list of keys the game asked the texture pack for (one key per line, or dump-index.txt
lines: the key is the first word). A game key matches a texture when it is the texture's key0 (XXH3
of the top level) or its key1 (the level-1 key of views that start at level 1).

The pack size estimate follows build_pack.py and the launcher: Quick and Balanced extract colour
textures only, Best all of them; at least 128 px; flat textures are not written; output BC1 stays
BC1 (8 bytes per block), the rest becomes BC7 (16), with a full mip chain (4/3).
"""
import argparse
import collections
import os
import sys

SRGB = {132, 134, 136, 138, 146}
BC1 = {131, 132, 133, 134}
PRESETS = {"quick": (512, 2048, False), "balanced": (2048, 4096, False), "best": (2048, 4096, True)}


def read_keys(path):
    """keys.txt of kz_texextract --keys -> list of dicts (one per texture record)."""
    out = []
    with open(path, encoding="utf-8") as f:
        for line in f:
            p = line.split()
            if len(p) < 10:
                continue
            out.append({"k0": p[0], "k1": None if p[1] == "-" else p[1], "w": int(p[2]), "h": int(p[3]),
                        "fmt": int(p[4]), "levels": int(p[5]), "nst": int(p[6]), "flat": p[7] == "1",
                        "origin": p[8], "lump": " ".join(p[9:])})
    return out


def read_game_keys(path):
    keys = []
    with open(path, encoding="utf-8") as f:
        for line in f:
            p = line.split()
            if p:
                keys.append(p[0].lower())
    return keys


def out_bytes(t, preset):
    """Bytes this texture adds to a pack of that preset (0 = not built), as build_pack.py does."""
    in_limit, out_limit, data_too = PRESETS[preset]
    w, h, fmt = t["w"], t["h"], t["fmt"]
    side = max(w, h)
    if t["flat"] or side < 128:
        return 0
    if fmt in SRGB:
        if side > in_limit or side * 2 > out_limit:
            return 0
        scale = 4
        while scale > 1 and side * scale > out_limit:
            scale //= 2
    elif data_too and side * 2 <= out_limit:
        scale = 2
    else:
        return 0
    bpb = 8 if fmt in BC1 else 16
    return int(max(1, w * scale // 4) * max(1, h * scale // 4) * bpb * 4 / 3) + 148


def unique(textures):
    """First record of each key0, as the extractor writes them (it skips keys already written)."""
    seen, out = set(), []
    for t in textures:
        if t["k0"] not in seen:
            seen.add(t["k0"])
            out.append(t)
    return out


def main():
    ap = argparse.ArgumentParser()
    ap.add_argument("before")
    ap.add_argument("after")
    ap.add_argument("--game", action="append", default=[], help="keys the game asked for")
    ap.add_argument("--missing", help="dump-index lines of game keys the old pack did not have")
    ap.add_argument("--out")
    args = ap.parse_args()
    sys.stdout.reconfigure(encoding="utf-8")

    before, after = read_keys(args.before), read_keys(args.after)
    ub, ua = unique(before), unique(after)
    kb = {t["k0"] for t in ub} | {t["k1"] for t in before if t["k1"]}
    ka = {t["k0"] for t in ua} | {t["k1"] for t in after if t["k1"]}
    k0b, k0a = {t["k0"] for t in ub}, {t["k0"] for t in ua}
    lines = []
    say = lines.append

    say("# Texture key coverage, before and after\n")
    say(f"- before: `{args.before}`\n- after: `{args.after}`\n")
    say("| | before | after |\n|---|---|---|")
    say(f"| texture records found | {len(before)} | {len(after)} |")
    say(f"| distinct top-level keys (key0) | {len(k0b)} | {len(k0a)} |")
    say(f"| distinct keys incl. level-1 keys | {len(kb)} | {len(ka)} |")
    say(f"| records from patched lumps | {sum(t['origin'] == 'patched' for t in before)} | "
        f"{sum(t['origin'] == 'patched' for t in after)} |")
    say(f"| lumps with textures | {len({t['lump'] for t in before})} | {len({t['lump'] for t in after})} |")
    new0, gone0 = k0a - k0b, k0b - k0a
    say(f"\nkey0 only after: **{len(new0)}**; key0 only before (old bytes the game no longer reads): "
        f"**{len(gone0)}**\n")

    by_lump = collections.Counter(t["lump"] for t in ua if t["k0"] in new0)
    if by_lump:
        say("Lumps with the most new keys:\n")
        for lump, n in by_lump.most_common(15):
            say(f"- {n:5d}  {lump}")
        say("")

    for path in args.game:
        g = read_game_keys(path)
        gs = set(g)
        mb, ma = gs & kb, gs & ka
        say(f"## Game keys: `{os.path.basename(path)}` ({len(gs)} distinct)\n")
        say(f"- matched before: {len(mb)} ({100 * len(mb) / max(1, len(gs)):.1f}%)")
        say(f"- matched after: {len(ma)} ({100 * len(ma) / max(1, len(gs)):.1f}%)")
        say(f"- newly matched: {len(ma - mb)}; lost: {len(mb - ma)}; still unmatched: {len(gs - ka)}\n")
        if ma - mb:
            info = {t["k0"]: t for t in after}
            info.update({t["k1"]: t for t in after if t["k1"]})
            say("Newly matched (key, size, format, lump):\n")
            for k in sorted(ma - mb)[:60]:
                t = info[k]
                say(f"- `{k}` {t['w']}x{t['h']} fmt {t['fmt']} {'(level-1 key) ' if k != t['k0'] else ''}{t['lump']}")
            say("")

    if args.missing:
        miss = read_game_keys(args.missing)
        found = [k for k in miss if k in ka]
        say(f"## The earlier unmatched list (`{os.path.basename(args.missing)}`, {len(miss)} keys)\n")
        say(f"- found after: **{len(found)}** of {len(miss)}; found before: {sum(k in kb for k in miss)}\n")

    say("## Pack size change per preset (estimate, build_pack.py rules)\n")
    say("| preset | textures before | textures after | added | dropped | GB before | GB after | change GB |")
    say("|---|---|---|---|---|---|---|---|")
    for preset in PRESETS:
        def total(us):
            return sum(out_bytes(t, preset) for t in us), sum(1 for t in us if out_bytes(t, preset))
        b_bytes, b_n = total(ub)
        a_bytes, a_n = total(ua)
        add = sum(1 for t in ua if t["k0"] in new0 and out_bytes(t, preset))
        drop = sum(1 for t in ub if t["k0"] in gone0 and out_bytes(t, preset))
        say(f"| {preset} | {b_n} | {a_n} | {add} | {drop} | {b_bytes / 1e9:.2f} | {a_bytes / 1e9:.2f} | "
            f"{(a_bytes - b_bytes) / 1e9:+.2f} |")
    say("\nA pack built before the change keeps its old textures; a rebuild adds the new keys "
        "(the builder skips keys already built), so an existing pack grows by the 'added' rows "
        "and does not shrink.\n")

    text = "\n".join(lines) + "\n"
    if args.out:
        with open(args.out, "w", encoding="utf-8", newline="\n") as f:
            f.write(text)
    print(text)


if __name__ == "__main__":
    main()

"""Pool /probe/language wish-word readings across reloads.

The probe's hearer tallies count since the world was loaded, so every reload starts them at zero and short
windows are noisy. This keeps a pool: each run reads the probe, and if any tally has fallen since the last run
(a reload), the last run's tallies are banked before the new ones are counted. Pooled = banked + current.

Tallies between the last run and a reload are lost, so run it before reloading where possible.

    python tools/pool_readings.py [--port 49200] [--pool PATH] [--bank FILE.json ...] [--min 30]

--bank adds a saved /probe/language reading to the bank by hand (for windows read before the pool existed).
"""
import argparse
import json
import pathlib
import urllib.request

DEFAULT_POOL = pathlib.Path.home() / "Documents" / "bitzkey" / "language-pool.json"


def tallies(reading: dict) -> dict:
    """Every {hearers, met_share} under species.X.wish_words, as path -> [hearers, met]."""
    found = {}

    def walk(node, path):
        if isinstance(node, dict):
            if "hearers" in node and "met_share" in node:
                hearers = node["hearers"] or 0
                found[path] = [hearers, round((node["met_share"] or 0) * hearers)]
                return
            for key, value in node.items():
                walk(value, f"{path}.{key}" if path else key)

    for species, part in reading.get("species", {}).items():
        walk(part.get("wish_words", {}), species)
    return found


def add(into: dict, more: dict) -> None:
    for path, (hearers, met) in more.items():
        total = into.setdefault(path, [0, 0])
        total[0] += hearers
        total[1] += met


def main() -> None:
    parser = argparse.ArgumentParser()
    parser.add_argument("--port", type=int, default=49200)
    parser.add_argument("--pool", type=pathlib.Path, default=DEFAULT_POOL)
    parser.add_argument("--bank", nargs="*", default=[], help="saved readings to bank by hand")
    parser.add_argument("--min", type=int, default=30, help="hide rows with fewer recognised or unrecognised hearers")
    args = parser.parse_args()

    pool = json.loads(args.pool.read_text()) if args.pool.exists() else {"banked": {}, "last": {}, "segments": [], "turn": None}
    for path in args.bank:
        reading = json.loads(pathlib.Path(path).read_text(encoding="utf-8"))
        add(pool["banked"], tallies(reading))
        pool["segments"].append({"banked_by_hand": path, "turn": reading.get("turn")})

    with urllib.request.urlopen(f"http://127.0.0.1:{args.port}/probe/language", timeout=60) as answer:
        reading = json.load(answer)
    now = tallies(reading)
    if any(now.get(path, [0, 0])[0] < hearers for path, (hearers, _) in pool["last"].items()):
        add(pool["banked"], pool["last"])  # a reload: the last window ends where it was last read
        pool["segments"].append({"banked_at_reload_seen": reading.get("turn"), "last_read": pool["turn"]})
    pool["last"], pool["turn"] = now, reading.get("turn")
    args.pool.parent.mkdir(parents=True, exist_ok=True)
    args.pool.write_text(json.dumps(pool))

    pooled = {path: list(value) for path, value in pool["banked"].items()}
    add(pooled, now)
    print(f"turn {reading.get('turn')}; {len(pool['segments'])} banked windows plus the current one")
    pairs = {}
    for path, (hearers, met) in pooled.items():
        for side in ("recognised", "not_recognised"):
            if path.endswith("." + side):
                pairs.setdefault(path[: -len(side) - 1], {})[side] = (hearers, met)
    for row, sides in sorted(pairs.items()):
        if len(sides) < 2 or min(sides["recognised"][0], sides["not_recognised"][0]) < args.min:
            continue
        (rh, rm), (nh, nm) = sides["recognised"], sides["not_recognised"]
        rs, ns = rm / rh, nm / nh
        se = (rs * (1 - rs) / rh + ns * (1 - ns) / nh) ** 0.5
        z = (rs - ns) / se if se > 0 else 0.0
        print(f"{row:45s} recognised {rs:6.1%} ({rh:6d})  not {ns:6.1%} ({nh:6d})  z {z:+5.1f}")
    for path in sorted(pooled):
        if ".pairs." in path and pooled[path][0] >= args.min:
            hearers, met = pooled[path]
            print(f"{path:45s} met {met / hearers:6.1%} ({hearers})")


if __name__ == "__main__":
    main()

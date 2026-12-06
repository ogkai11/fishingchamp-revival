"""Writes the world rules the LUI scenarios run with (copies of data/world_rules.json):

  lui_quest.json  clock 12:00; The Sanctuary spawns at (26, 13) on the path below the quest NPC
                  N002_Quest (20.64, 19.08) (the spawn camera looks along +Z); the
                  Sanctuary pool holds only Pale Chub (36), the fish quest 1 asks for, so three
                  catches finish it.
  lui_cook.json   clock 12:00; The Sanctuary spawns at (28, 12), the bait spot (34.05..39.06,
                  13.05..18.11) to the right on screen.
  lui_cash.json   clock 12:00 (the built-in spawn).
  fix2_repair.json  clock 12:00; The Sanctuary spawns at (67, 109.5), 3.9 below the repair NPC
                  N003_Durab (67.03, 113.41): close enough to talk (squared distance < 16).

usage: python -I lui_rules.py <data/world_rules.json> <out dir>
"""
import json
import os
import sys


def main() -> int:
    src, out = sys.argv[1], sys.argv[2]
    with open(src, encoding="utf-8") as f:
        base = json.load(f)
    os.makedirs(out, exist_ok=True)

    def fixed_clock(r):
        r["time"]["mode"] = "fixed"
        r["time"]["hour"] = 12

    def sanctuary(r):
        for s in r["maps"]:
            if s.get("index") == 0:
                return s
        raise SystemExit("lui_rules: no Sanctuary server row")

    def write(name, r):
        with open(os.path.join(out, name), "w", encoding="utf-8") as f:
            json.dump(r, f, indent=1, ensure_ascii=False)

    r = json.loads(json.dumps(base))
    fixed_clock(r)
    sanctuary(r)["spawn"] = [26.0, 13.0]
    for p in r["fishing"]["pools"]:
        if p.get("map") == 0:
            p["fish"] = [[36, 100]]
    write("lui_quest.json", r)

    r = json.loads(json.dumps(base))
    fixed_clock(r)
    sanctuary(r)["spawn"] = [28.0, 12.0]
    write("lui_cook.json", r)

    r = json.loads(json.dumps(base))
    fixed_clock(r)
    write("lui_cash.json", r)

    r = json.loads(json.dumps(base))
    fixed_clock(r)
    sanctuary(r)["spawn"] = [67.0, 109.5]
    write("fix2_repair.json", r)
    return 0


if __name__ == "__main__":
    sys.exit(main())

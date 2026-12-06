#!/usr/bin/env python3
"""Compare two Log.txt files after normalising what legitimately differs between runs.

    python -I tools/log_diff.py out/profiles/a/Log.txt out/profiles/b/Log.txt
    python -I tools/log_diff.py --self-test

Used for the G1 determinism check: two runs of the same scenario with --fixed-dt must give
identical logs. The only wall-clock data in Log.txt is the original LeCLogger header and
footer (engine/core/log.h): the date line ("Sunday, May 17, 2026") and the "H:M:S" time
lines. Those become <DATE> and <TIME>. Everything else (state changes with frame numbers,
scenario commands, screenshots, UI messages) must match line for line.
Exit 0 when equal, 1 when different (the first differences are printed), 2 on bad input.
"""
import re
import sys
from pathlib import Path

DATE_RE = re.compile(r"^(Monday|Tuesday|Wednesday|Thursday|Friday|Saturday|Sunday), "
                     r"[A-Z][a-z]+ \d{1,2}, \d{4}$")
TIME_RE = re.compile(r"^\d{1,2}:\d{1,2}:\d{1,2}$")


def normalise(lines):
    out = []
    for line in lines:
        if DATE_RE.match(line):
            out.append("<DATE>")
        elif TIME_RE.match(line):
            out.append("<TIME>")
        else:
            out.append(line)
    return out


def diff(a, b):
    """Returns a list of (line_no, left, right) for differing lines (1-based)."""
    na, nb = normalise(a), normalise(b)
    result = []
    for i in range(max(len(na), len(nb))):
        left = na[i] if i < len(na) else "<missing>"
        right = nb[i] if i < len(nb) else "<missing>"
        if left != right:
            result.append((i + 1, left, right))
    return result


def self_test():
    a = ["Copyright(c) 2007 Beto Interactive Co.,Ltd.", "Logging Started.", "",
         "Sunday, May 17, 2026", "10:51:1", "", "Application Start!", "State begin 1 at frame 0",
         "", "", "10:52:15", "Logging Finished."]
    b = list(a)
    b[3] = "Monday, November 16, 2026"
    b[4] = "9:3:59"
    b[10] = "9:4:0"
    assert diff(a, b) == [], diff(a, b)
    c = list(b)
    c[7] = "State begin 1 at frame 1"
    d = diff(a, c)
    assert d == [(8, "State begin 1 at frame 0", "State begin 1 at frame 1")], d
    assert diff(a, a[:-1]) == [(12, "Logging Finished.", "<missing>")]
    print("log_diff self-test OK")
    return 0


def main():
    args = sys.argv[1:]
    if args == ["--self-test"]:
        return self_test()
    if len(args) != 2:
        print(__doc__, file=sys.stderr)
        return 2
    texts = []
    for p in map(Path, args):
        if not p.is_file():
            print(f"log_diff: file not found: {p}", file=sys.stderr)
            return 2
        texts.append(p.read_text(encoding="utf-8", errors="replace").splitlines())
    d = diff(*texts)
    if not d:
        print(f"log_diff: identical after normalising dates/times ({len(texts[0])} lines)")
        return 0
    print(f"log_diff: {len(d)} differing line(s)")
    for n, left, right in d[:20]:
        print(f"  line {n}:\n    < {left}\n    > {right}")
    return 1


if __name__ == "__main__":
    sys.exit(main())

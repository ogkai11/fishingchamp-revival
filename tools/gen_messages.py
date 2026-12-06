#!/usr/bin/env python3
"""Build-time generator for the FL_NETWORK message codec (phase W1).

Reads
  data/protocol/messages.json          snapshot of report 03's catalog (225 messages)
  data/protocol/layout_overrides.json  our corrections for the 20 messages a flat list cannot express
  data/protocol/senders.json           every original Send* function
and writes C++ into <out>/fl_network/generated/:
  messages.h / messages.cpp   one struct per message (serialize/deserialize, opcode, name, upper_name)
                              plus the MessageInfo table (addresses, layout string, factory)
  senders.h / senders.cpp     one send_* function per original Send* function

Only files whose content changed are rewritten, so a re-run does not trigger a rebuild.

Usage:
  python -I tools/gen_messages.py --out <dir>          # generate
  python -I tools/gen_messages.py --check              # validate inputs only, print a summary
  python -I tools/gen_messages.py --dump-layouts       # print the layout string of every message

Layout language (also stored per message in MessageInfo::layout and interpreted by the tests):
  <type>[:name][@off]   scalar or short string; type = u8 i8 u16 i16 u32 i32 f32 u64 str8
  raw16<N[:name]        u16 length + bytes; the original reader skips the bytes when length >= N
  [[N][:name] ... ]     list of records; no N = u32 count prefix, N = fixed count without prefix
  ?f==v{ ... }[:{ ... }] / ?f!=v{ ... }   condition on an earlier scalar field f
  ?rem{ <u8 flag> ... }  optional tail: written when flag == 1, read when bytes remain
"""
from __future__ import annotations

import argparse
import json
import os
import re
import sys
from dataclasses import dataclass, field as dc_field
from pathlib import Path

ROOT = Path(__file__).resolve().parent.parent
SCALARS = {  # type -> (C++ type, wire width, stream method suffix, original read slot, write slot)
    "u8": ("std::uint8_t", 1, "u8", 0x2C, 0x5C),
    "i8": ("std::int8_t", 1, "i8", 0x30, 0x60),
    "u16": ("std::uint16_t", 2, "u16", 0x28, 0x58),
    "i16": ("std::int16_t", 2, "i16", 0x24, 0x54),
    "u32": ("std::uint32_t", 4, "u32", 0x20, 0x50),
    "i32": ("std::int32_t", 4, "i32", 0x14, 0x44),
    "f32": ("float", 4, "f32", 0x1C, 0x4C),
    "u64": ("std::uint64_t", 8, "u64", 0x10, 0x40),
}
CPP_KEYWORDS = set("""alignas alignof and and_eq asm auto bitand bitor bool break case catch char char8_t char16_t
char32_t class compl concept const consteval constexpr constinit const_cast continue co_await co_return co_yield
decltype default delete do double dynamic_cast else enum explicit export extern false float for friend goto if
inline int long mutable namespace new noexcept not not_eq nullptr operator or or_eq private protected public
register reinterpret_cast requires return short signed sizeof static static_assert static_cast struct switch
template this thread_local throw true try typedef typeid typename union unsigned using virtual void volatile
wchar_t while xor xor_eq""".split())
RESERVED = CPP_KEYWORDS | {"create", "get_opcode", "get_name", "deserialize", "serialize", "info", "std", "fc"}
TYPE_WORDS = {"u8", "i8", "u16", "i16", "u32", "i32", "f32", "u64", "str", "str8", "raw", "f", "list"}


class GenError(Exception):
    pass


# ----------------------------------------------------------------------------- layout tree
@dataclass
class Scalar:
    type: str
    name: str = ""
    off: str | None = None

@dataclass
class Str8:
    name: str = ""
    off: str | None = None

@dataclass
class Raw16:
    cap: int
    name: str = ""
    off: str | None = None

@dataclass
class ListNode:
    fixed: int | None
    record: list
    name: str = ""

@dataclass
class Cond:
    kind: str            # "field" or "rem"
    ref: str = ""
    op: str = "=="
    value: int = 0
    then: list = dc_field(default_factory=list)
    other: list = dc_field(default_factory=list)


def flatten_types(nodes):
    """Wire types in source text order (all branches, list records once)."""
    out = []
    for n in nodes:
        if isinstance(n, Scalar):
            out.append(n.type)
        elif isinstance(n, Str8):
            out.append("str8")
        elif isinstance(n, Raw16):
            out += ["u16", "raw"]
        elif isinstance(n, ListNode):
            if n.fixed is None:
                out.append("u32")  # the count
            out.append(("LIST", tuple(flatten_types(n.record))))
        elif isinstance(n, Cond):
            out += flatten_types(n.then) + flatten_types(n.other)
    return out


# ----------------------------------------------------------------------------- parsing
TOKEN_RE = re.compile(r"\s+")

def parse_layout(text: str):
    toks = [t for t in TOKEN_RE.split(text.strip()) if t]
    pos = 0

    def parse_seq(end_tokens):
        nonlocal pos
        seq = []
        while pos < len(toks) and toks[pos] not in end_tokens:
            seq.append(parse_item())
        return seq

    def name_off(rest):
        name, off = rest, None
        if "@" in rest:
            name, off = rest.split("@", 1)
        return name, off

    def parse_item():
        nonlocal pos
        t = toks[pos]
        pos += 1
        if t.startswith("["):
            spec = t[1:]
            fixed, name = None, ""
            if ":" in spec:
                spec, name = spec.split(":", 1)
            if spec:
                fixed = int(spec, 0)
            rec = parse_seq({"]"})
            if pos >= len(toks):
                raise GenError(f"unclosed list in layout: {text}")
            pos += 1
            return ListNode(fixed, rec, name)
        if t.startswith("?"):
            m = re.fullmatch(r"\?(rem|(\w+)(==|!=)(-?\w+))\{", t)
            if not m:
                raise GenError(f"bad condition token {t!r}")
            then = parse_seq({"}", "}:{"})
            if pos >= len(toks):
                raise GenError(f"unclosed condition in layout: {text}")
            close = toks[pos]
            pos += 1
            other = []
            if close == "}:{":
                other = parse_seq({"}"})
                pos += 1
            if m.group(1) == "rem":
                if other:
                    raise GenError("?rem cannot have an else branch")
                return Cond("rem", then=then)
            return Cond("field", m.group(2), m.group(3), int(m.group(4), 0), then, other)
        if t.startswith("raw16<"):
            m = re.fullmatch(r"raw16<(\d+)(?::([^@]*))?(?:@(.*))?", t)
            if not m:
                raise GenError(f"bad raw token {t!r}")
            return Raw16(int(m.group(1)), m.group(2) or "", m.group(3))
        typ, _, rest = t.partition(":")
        name, off = name_off(rest)
        if "@" in typ:
            typ, off = typ.split("@", 1)
        if typ == "str8":
            return Str8(name, off)
        if typ not in SCALARS:
            raise GenError(f"unknown type {typ!r} in layout: {text}")
        return Scalar(typ, name, off)

    seq = parse_seq(set())
    if pos != len(toks):
        raise GenError(f"trailing tokens in layout: {text}")
    return seq


def to_layout_string(nodes, with_off=False):
    parts = []
    for n in nodes:
        if isinstance(n, Scalar):
            parts.append(f"{n.type}:{n.name}" + (f"@{n.off}" if with_off and n.off else ""))
        elif isinstance(n, Str8):
            parts.append(f"str8:{n.name}" + (f"@{n.off}" if with_off and n.off else ""))
        elif isinstance(n, Raw16):
            parts.append(f"raw16<{n.cap}:{n.name}")
        elif isinstance(n, ListNode):
            parts.append(f"[{n.fixed if n.fixed is not None else ''}:{n.name}")
            parts.append(to_layout_string(n.record, with_off))
            parts.append("]")
        elif isinstance(n, Cond):
            head = "?rem{" if n.kind == "rem" else f"?{n.ref}{n.op}{n.value}{{"
            parts.append(head)
            if n.then:
                parts.append(to_layout_string(n.then, with_off))
            if n.other:
                parts.append("}:{")
                parts.append(to_layout_string(n.other, with_off))
            parts.append("}")
    return " ".join(p for p in parts if p)


# ----------------------------------------------------------------------------- naming
def ident(raw: str) -> str:
    s = re.sub(r"[^0-9A-Za-z_]+", "_", raw).strip("_").lower()
    if not s:
        return ""
    if s[0].isdigit():
        s = "f_" + s
    return s


def camel(snake: str) -> str:
    return "".join(p[:1].upper() + p[1:] for p in snake.split("_") if p)


def split_list_name(raw: str):
    """'servers[id,name,u16 a]' -> ('servers', ['id','name','u16 a'])"""
    m = re.fullmatch(r"\s*([^\[]*)\[(.*)\]\s*", raw)
    if not m:
        return raw, None
    inner = [x.strip() for x in m.group(2).split(",")]
    return m.group(1), inner


def assign_names(nodes, prefix="f"):
    """Gives every unnamed node a name and makes names unique and legal (in place)."""
    used = set()

    def fix(n, idx):
        base = ident(n.name) if n.name else ""
        if not base or base in TYPE_WORDS:
            base = "entries" if isinstance(n, ListNode) else f"{prefix}{idx}"
        if base in RESERVED:
            base += "_"
        name, k = base, 2
        while name in used:
            name = f"{base}_{k}"
            k += 1
        used.add(name)
        n.name = name

    idx = 0

    def walk(seq):
        nonlocal idx
        for n in seq:
            if isinstance(n, Cond):
                walk(n.then)
                walk(n.other)
                continue
            fix(n, idx)
            idx += 1
            if isinstance(n, ListNode):
                assign_names(n.record, "f")

    walk(nodes)


# ----------------------------------------------------------------------------- catalog -> tree
def layout_from_catalog(msg):
    names = msg.get("field_names")
    fields = msg["fields"]
    use_names = names is not None and len(names) == len(fields)
    nodes = []
    for i, f in enumerate(fields):
        nm = names[i] if use_names else ""
        if f.get("list"):
            if not nodes or not isinstance(nodes[-1], Scalar) or nodes[-1].type != "u32":
                raise GenError(f"{msg['name']}: list field {i} has no u32 count before it "
                               "(needs an entry in layout_overrides.json)")
            nodes.pop()
            lname, rnames = split_list_name(nm) if nm else ("", None)
            rec = []
            for j, r in enumerate(f["record"]):
                rn = ""
                if rnames is not None:
                    usable = [x for x in rnames if x != "..."]
                    if "..." in rnames or len(rnames) == len(f["record"]):
                        if j < len(usable) and (len(rnames) == len(f["record"]) or j < rnames.index("...")):
                            rn = usable[j]
                if r["type"] == "str8":
                    rec.append(Str8(rn))
                elif r["type"] in SCALARS:
                    rec.append(Scalar(r["type"], rn))
                else:
                    raise GenError(f"{msg['name']}: unsupported record type {r['type']}")
            nodes.append(ListNode(None, rec, lname or "entries"))
            continue
        t = f["type"]
        if t == "str8":
            nodes.append(Str8(nm, f.get("off")))
        elif t in SCALARS:
            nodes.append(Scalar(t, nm, f.get("off")))
        else:
            raise GenError(f"{msg['name']}: field type {t!r} needs an entry in layout_overrides.json")
    return nodes


def validate_conditions(msg_name, nodes):
    seen = {}

    def walk(seq, top):
        for n in seq:
            if isinstance(n, Scalar):
                if top:
                    seen[n.name] = n
            elif isinstance(n, ListNode):
                for r in n.record:
                    if isinstance(r, (Cond, ListNode, Raw16)):
                        raise GenError(f"{msg_name}: nested {type(r).__name__} inside a list record is not supported")
            elif isinstance(n, Cond):
                if not top:
                    raise GenError(f"{msg_name}: condition inside a list")
                if n.kind == "field":
                    if n.ref not in seen:
                        raise GenError(f"{msg_name}: condition on unknown/earlier-unread field {n.ref!r}")
                else:
                    if not n.then or not isinstance(n.then[0], Scalar) or n.then[0].type != "u8":
                        raise GenError(f"{msg_name}: ?rem block must start with a u8 flag")
                walk(n.then, top)
                walk(n.other, top)

    walk(nodes, True)


@dataclass
class Message:
    opcode: int
    name: str
    upper_name: str | None
    direction: str
    nodes: list
    raw: dict
    overridden: bool
    override_note: str = ""


def load_messages(catalog_path: Path, overrides_path: Path):
    cat = json.loads(catalog_path.read_text(encoding="utf-8"))
    ovr = json.loads(overrides_path.read_text(encoding="utf-8"))["messages"]
    msgs, seen_ops, seen_names = [], set(), set()
    used_overrides = set()
    for m in cat["messages"]:
        op = m["opcode"]
        if op in seen_ops:
            raise GenError(f"duplicate opcode {op:#x}")
        if not re.fullmatch(r"[A-Z][A-Za-z0-9]*", m["name"]) or m["name"] in seen_names:
            raise GenError(f"bad or duplicate message name {m['name']!r}")
        if not 0 <= op < 1000:
            raise GenError(f"{m['name']}: opcode {op} outside the 1000-entry PacketManager table")
        seen_ops.add(op)
        seen_names.add(m["name"])
        key = f"0x{op:04X}"
        if key in ovr:
            o = ovr[key]
            if o["name"] != m["name"]:
                raise GenError(f"override {key} names {o['name']} but the catalog has {m['name']}")
            nodes = parse_layout(o["layout"])
            if o.get("flat_matches_catalog"):
                cat_flat = flatten_types(layout_from_catalog_loose(m))
                if flatten_types(nodes) != cat_flat:
                    raise GenError(f"{m['name']}: override claims flat_matches_catalog but types differ:\n"
                                   f"  override {flatten_types(nodes)}\n  catalog  {cat_flat}")
            used_overrides.add(key)
            msgs.append(Message(op, m["name"], m.get("upper_name"), m["direction"], nodes, m, True,
                                o.get("evidence", "")))
        else:
            msgs.append(Message(op, m["name"], m.get("upper_name"), m["direction"], layout_from_catalog(m), m, False))
    unused = set(ovr) - used_overrides
    if unused:
        raise GenError(f"overrides for unknown opcodes: {sorted(unused)}")
    for msg in msgs:
        assign_names(msg.nodes)
        validate_conditions(msg.name, msg.nodes)
        if msg.direction not in ("S->C", "C->S", "both"):
            raise GenError(f"{msg.name}: bad direction {msg.direction}")
        if (msg.raw.get("addr") or {}).get("handler") and not msg.upper_name:
            raise GenError(f"{msg.name}: registered (has a handler) but no upper_name")
    msgs.sort(key=lambda x: x.opcode)
    return cat, msgs


def layout_from_catalog_loose(m):
    """Catalog list as a tree without the override checks (lists keep their u32 count where present)."""
    nodes = []
    for f in m["fields"]:
        if f.get("list"):
            nodes.append(ListNode(0, [Str8() if r["type"] == "str8" else Scalar(r["type"]) for r in f["record"]]))
        elif f["type"] == "str8":
            nodes.append(Str8())
        elif f["type"] == "raw_bytes":
            nodes.append(Scalar("u8", "raw"))
        else:
            nodes.append(Scalar(f["type"]))
    return nodes


# ----------------------------------------------------------------------------- sizes
def fixed_size(nodes):
    """Wire size when it does not depend on values, else None."""
    total = 0
    for n in nodes:
        if isinstance(n, Scalar):
            total += SCALARS[n.type][1]
        elif isinstance(n, ListNode) and n.fixed is not None:
            r = fixed_size(n.record)
            if r is None:
                return None
            total += r * n.fixed
        else:
            return None
    return total


def min_size(nodes):
    total = 0
    for n in nodes:
        if isinstance(n, Scalar):
            total += SCALARS[n.type][1]
        elif isinstance(n, Str8):
            total += 1
        elif isinstance(n, Raw16):
            total += 2
        elif isinstance(n, ListNode):
            total += min_size(n.record) * n.fixed if n.fixed is not None else 4
        elif isinstance(n, Cond):
            pass
    return total


# ----------------------------------------------------------------------------- C++ emission
def cpp_str(s: str) -> str:
    return '"' + s.replace("\\", "\\\\").replace('"', '\\"') + '"'


def hexaddr(s):
    return f"0x{int(s, 16):X}" if s else "0"


class Emitter:
    def __init__(self):
        self.h = []
        self.c = []

    # --- member declarations
    def decl_members(self, nodes, indent, entry_types):
        out = []
        for n in nodes:
            if isinstance(n, Cond):
                cond = "optional tail (written when the flag is 1, read when bytes remain)" if n.kind == "rem" \
                    else f"present when {n.ref} {n.op} {n.value}"
                out.append(f"{indent}// -- {cond}")
                out += self.decl_members(n.then, indent, entry_types)
                if n.other:
                    out.append(f"{indent}// -- otherwise")
                    out += self.decl_members(n.other, indent, entry_types)
                out.append(f"{indent}// --")
                continue
            if isinstance(n, Scalar):
                ctype = SCALARS[n.type][0]
                init = "0.0f" if n.type == "f32" else "0"
                cm = f"  // {n.type}" + (f", orig +{n.off}" if n.off else "")
                out.append(f"{indent}{ctype} {n.name} = {init};{cm}")
            elif isinstance(n, Str8):
                cm = "  // str8 (u8 length + bytes, cp949)" + (f", orig +{n.off}" if n.off else "")
                out.append(f"{indent}std::string {n.name};{cm}")
            elif isinstance(n, Raw16):
                out.append(f"{indent}std::vector<std::uint8_t> {n.name};  // u16 length + bytes (reader limit < {n.cap})")
            elif isinstance(n, ListNode):
                et = entry_types[id(n)]
                if n.fixed is not None:
                    out.append(f"{indent}std::array<{et}, {n.fixed}> {n.name}{{}};  // fixed {n.fixed} records, no count on the wire")
                else:
                    out.append(f"{indent}std::vector<{et}> {n.name};  // u32 count + records")
        return out

    # --- serialize / deserialize bodies
    def ser(self, nodes, indent, obj=""):
        out = []
        for n in nodes:
            if isinstance(n, Scalar):
                out.append(f"{indent}w.write_{SCALARS[n.type][2]}({obj}{n.name});")
            elif isinstance(n, Str8):
                out.append(f"{indent}w.write_str8({obj}{n.name});")
            elif isinstance(n, Raw16):
                out.append(f"{indent}w.write_u16(static_cast<std::uint16_t>({obj}{n.name}.size()));")
                out.append(f"{indent}if ({obj}{n.name}.size() > 0xFFFF) w.fail(\"raw block longer than 0xFFFF\");")
                out.append(f"{indent}w.write_bytes({obj}{n.name});")
            elif isinstance(n, ListNode):
                if n.fixed is None:
                    out.append(f"{indent}w.write_u32(static_cast<std::uint32_t>({obj}{n.name}.size()));")
                out.append(f"{indent}for (const auto& e : {obj}{n.name}) e.serialize(w);")
            elif isinstance(n, Cond):
                if n.kind == "rem":
                    out.append(f"{indent}if ({obj}{n.then[0].name} == 1) {{")
                else:
                    out.append(f"{indent}if ({obj}{n.ref} {n.op} {n.value}) {{")
                out += self.ser(n.then, indent + "  ", obj)
                if n.other:
                    out.append(f"{indent}}} else {{")
                    out += self.ser(n.other, indent + "  ", obj)
                out.append(f"{indent}}}")
        return out

    def deser(self, nodes, indent, entry_types):
        out = []
        for n in nodes:
            if isinstance(n, Scalar):
                out.append(f"{indent}if (!r.read_{SCALARS[n.type][2]}({n.name})) return false;")
            elif isinstance(n, Str8):
                out.append(f"{indent}if (!r.read_str8({n.name})) return false;")
            elif isinstance(n, Raw16):
                out.append(f"{indent}{{")
                out.append(f"{indent}  std::uint16_t fc_n = 0;")
                out.append(f"{indent}  if (!r.read_u16(fc_n)) return false;")
                out.append(f"{indent}  {n.name}.clear();")
                out.append(f"{indent}  if (fc_n < {n.cap} && !r.read_bytes({n.name}, fc_n)) return false;  // >= {n.cap}: bytes left unread, like the original")
                out.append(f"{indent}}}")
            elif isinstance(n, ListNode):
                if n.fixed is None:
                    ms = max(1, min_size(n.record))
                    out.append(f"{indent}{{")
                    out.append(f"{indent}  std::uint32_t fc_n = 0;")
                    out.append(f"{indent}  if (!r.read_u32(fc_n)) return false;")
                    out.append(f"{indent}  if (fc_n > r.remaining() / {ms}) return r.fail(\"list count larger than the body\");")
                    out.append(f"{indent}  {n.name}.resize(fc_n);")
                    out.append(f"{indent}  for (auto& e : {n.name})")
                    out.append(f"{indent}    if (!e.deserialize(r)) return false;")
                    out.append(f"{indent}}}")
                else:
                    out.append(f"{indent}for (auto& e : {n.name})")
                    out.append(f"{indent}  if (!e.deserialize(r)) return false;")
            elif isinstance(n, Cond):
                if n.kind == "rem":
                    out.append(f"{indent}if (r.remaining() > 0) {{  // ASSUMPTION A-W1-05")
                else:
                    out.append(f"{indent}if ({n.ref} {n.op} {n.value}) {{")
                out += self.deser(n.then, indent + "  ", entry_types)
                if n.other:
                    out.append(f"{indent}}} else {{")
                    out += self.deser(n.other, indent + "  ", entry_types)
                out.append(f"{indent}}}")
        return out


def collect_lists(nodes, acc):
    for n in nodes:
        if isinstance(n, ListNode):
            acc.append(n)
        elif isinstance(n, Cond):
            collect_lists(n.then, acc)
            collect_lists(n.other, acc)
    return acc


DIRS = {"S->C": "Direction::kServerToClient", "C->S": "Direction::kClientToServer", "both": "Direction::kBoth"}


def gen_messages(cat, msgs):
    e = Emitter()
    H = e.h
    C = e.c
    H += [
        "// GENERATED by tools/gen_messages.py from data/protocol/messages.json and",
        "// data/protocol/layout_overrides.json. Do not edit; edit the inputs and rebuild.",
        "//",
        "// One struct per original message class (225). Field order is the wire order of the",
        "// original Deserialize (S->C) / Serialize (C->S) virtuals (vtable +0x10 / +0x14).",
        "#pragma once",
        "",
        "#include <array>",
        "#include <cstdint>",
        "#include <memory>",
        "#include <span>",
        "#include <string>",
        "#include <string_view>",
        "#include <vector>",
        "",
        "#include \"fl_network/message.h\"",
        "",
        "namespace fc::net::msg {",
        "",
        f"inline constexpr std::size_t kMessageCount = {len(msgs)};",
        "",
    ]
    C += [
        "// GENERATED by tools/gen_messages.py. Do not edit.",
        "#include \"fl_network/generated/messages.h\"",
        "",
        "#include <algorithm>",
        "",
        "namespace fc::net::msg {",
        "",
    ]
    for m in msgs:
        a = m.raw.get("addr") or {}  # the original addresses (absent in a copy without them)
        lists = collect_lists(m.nodes, [])
        entry_types = {}
        used_types = set()
        for ln in lists:
            base = camel(ln.name) + "Entry"
            t, k = base, 2
            while t in used_types:
                t = f"{base}{k}"
                k += 1
            used_types.add(t)
            entry_types[id(ln)] = t
        upper = m.upper_name or ""
        title = f"// 0x{m.opcode:04X} {m.name} ({m.direction})"
        H.append(title)
        if m.overridden:
            H.append(f"// Layout from layout_overrides.json: {m.override_note}"[:300])
        H.append(f"struct {m.name} final : Message {{")
        H.append(f"  static constexpr std::uint16_t kOpcode = 0x{m.opcode:04X};")
        H.append(f"  static constexpr std::string_view kName = {cpp_str(m.name)};")
        H.append(f"  static constexpr std::string_view kUpperName = {cpp_str(upper)};")
        H.append(f"  static constexpr Direction kDirection = {DIRS[m.direction]};")
        for ln in lists:
            et = entry_types[id(ln)]
            H.append(f"  struct {et} {{")
            H += e.decl_members(ln.record, "    ", entry_types)
            H.append("    void serialize(StreamWriter& w) const;")
            H.append("    bool deserialize(StreamReader& r);")
            H.append("  };")
        members = e.decl_members(m.nodes, "  ", entry_types)
        H += members
        H.append("")
        H.append(f"  std::unique_ptr<Message> create() const override {{ return std::make_unique<{m.name}>(); }}")
        H.append("  std::uint16_t get_opcode() const override { return kOpcode; }")
        H.append("  std::string_view get_name() const override { return kName; }")
        H.append("  bool deserialize(StreamReader& r) override;")
        H.append("  void serialize(StreamWriter& w) const override;")
        H.append("  const MessageInfo& info() const override;")
        H.append("};")
        H.append("")
        # implementations
        for ln in lists:
            et = entry_types[id(ln)]
            C.append(f"void {m.name}::{et}::serialize(StreamWriter& w) const {{")
            C += e.ser(ln.record, "  ")
            C.append("}")
            C.append(f"bool {m.name}::{et}::deserialize(StreamReader& r) {{")
            C += e.deser(ln.record, "  ", entry_types)
            C.append("  return true;")
            C.append("}")
        if m.nodes:
            C.append(f"void {m.name}::serialize(StreamWriter& w) const {{")
            C += e.ser(m.nodes, "  ")
            C.append("}")
            C.append(f"bool {m.name}::deserialize(StreamReader& r) {{")
            C += e.deser(m.nodes, "  ", entry_types)
            C.append("  return true;")
            C.append("}")
        else:
            C.append(f"void {m.name}::serialize(StreamWriter&) const {{}}")
            C.append(f"bool {m.name}::deserialize(StreamReader&) {{ return true; }}")
        C.append(f"const MessageInfo& {m.name}::info() const {{ return *find_message_info(kOpcode); }}")
        C.append("")

    # info table
    C.append("namespace {")
    C.append("template <class T> std::unique_ptr<Message> make() { return std::make_unique<T>(); }")
    C.append("constexpr MessageInfo kInfos[] = {")
    for m in msgs:
        a = m.raw.get("addr") or {}
        fs = fixed_size(m.nodes)
        C.append(
            f"  {{0x{m.opcode:04X}, {cpp_str(m.name)}, {cpp_str(m.upper_name or '')}, {DIRS[m.direction]}, "
            f"{cpp_str(to_layout_string(m.nodes))}, {fs if fs is not None else -1}, {min_size(m.nodes)}, "
            f"{hexaddr(m.raw.get('vtable'))}, {hexaddr(a.get('deserialize'))}, {hexaddr(a.get('serialize'))}, "
            f"{hexaddr(a.get('handler'))}, {cpp_str(m.raw.get('core') or '')}, {'true' if m.overridden else 'false'}, "
            f"&make<{m.name}>}},")
    C.append("};")
    C.append("}  // namespace")
    C.append("")
    C.append("std::span<const MessageInfo> all_message_infos() { return kInfos; }")
    C.append("")
    C.append("const MessageInfo* find_message_info(std::uint16_t opcode) {")
    C.append("  auto it = std::lower_bound(std::begin(kInfos), std::end(kInfos), opcode,")
    C.append("                             [](const MessageInfo& i, std::uint16_t op) { return i.opcode < op; });")
    C.append("  return it != std::end(kInfos) && it->opcode == opcode ? &*it : nullptr;")
    C.append("}")
    C.append("")
    C.append("const MessageInfo* find_message_info(std::string_view name) {")
    C.append("  for (const auto& i : kInfos)")
    C.append("    if (i.name == name) return &i;")
    C.append("  return nullptr;")
    C.append("}")
    C.append("")
    C.append("std::unique_ptr<Message> create_message(std::uint16_t opcode) {")
    C.append("  const MessageInfo* i = find_message_info(opcode);")
    C.append("  return i ? i->create() : nullptr;")
    C.append("}")
    C.append("")
    C.append("}  // namespace fc::net::msg")
    H += [
        "// All 225 messages, sorted by opcode.",
        "std::span<const MessageInfo> all_message_infos();",
        "const MessageInfo* find_message_info(std::uint16_t opcode);",
        "const MessageInfo* find_message_info(std::string_view name);",
        "// A fresh, default-valued message of any catalog opcode (nullptr if unknown).",
        "std::unique_ptr<Message> create_message(std::uint16_t opcode);",
        "",
        "}  // namespace fc::net::msg",
    ]
    return "\n".join(H) + "\n", "\n".join(C) + "\n"


def snake(name):
    s = re.sub(r"(?<=[a-z0-9])([A-Z])", r"_\1", name)
    s = re.sub(r"(?<=[A-Z])([A-Z][a-z])", r"_\1", s)
    return s.lower()


def gen_senders(senders, msgs):
    by_name = {m.name: m for m in msgs}
    count = {}
    for s in senders:
        if isinstance(s["message"], str):
            count[(s["message"], s["function"])] = count.get((s["message"], s["function"]), 0) + 1
    per_msg = {}
    for (name, fn) in count:
        per_msg.setdefault(name, set()).add(fn)
    H = [
        "// GENERATED by tools/gen_messages.py from data/protocol/senders.json. Do not edit.",
        "//",
        "// Each takes the filled message and sends it the way the original does:",
        "// How each original function fills its fields from game state is ported by the phase that",
        "// calls it (W2+); the wire format and the connection/slot choice are fixed here.",
        "#pragma once",
        "",
        "#include \"fl_network/generated/messages.h\"",
        "#include \"fl_network/send_message.h\"",
        "",
        "namespace fc::net {",
        "",
    ]
    C = [
        "// GENERATED by tools/gen_messages.py. Do not edit.",
        "#include \"fl_network/generated/senders.h\"",
        "",
        "namespace fc::net {",
        "",
    ]
    done = set()
    table = []
    for s in senders:
        name = s["message"]
        if not isinstance(name, str) or (name, s["function"]) in done:
            continue
        if name == "LogoutReq":
            continue  # uses both connections: hand-written in send_message.cpp
        done.add((name, s["function"]))
        if name not in by_name:
            raise GenError(f"senders.json names unknown message {name}")
        m = by_name[name]
        if m.direction not in ("C->S", "both"):
            raise GenError(f"sender {s['function']} sends {name}, which is not client-to-server")
        fname = "send_" + snake(name)
        if len(per_msg[name]) > 1:
            fname += "_" + s["function"][2:].lower()
        conn = s["connection"]
        slot = s["limiter_slot"]
        if conn == "game" and not isinstance(slot, int):
            raise GenError(f"sender {s['function']}: limiter slot not resolved ({slot})")
        sig = f"SendResult {fname}(NetClient& net, const msg::{name}& m)"
        H.append(sig + ";")
        C.append(sig + " {")
        if conn == "game":
            C.append(f"  return net.send_game(m, {slot});")
        else:
            C.append("  return net.send_login(m);")
        C.append("}")
        C.append("")
        table.append((s["function"], name, conn, slot if conn == "game" else -1, fname))
    H.append("")
    H.append("// The sender table above as data (tests, docs).")
    H.append("struct SenderInfo {")
    H.append("  std::uint32_t orig_function;")
    H.append("  std::uint16_t opcode;")
    H.append("  bool login_connection;")
    H.append("  int limiter_slot;  // -1 = never limited")
    H.append("  std::string_view function_name;")
    H.append("};")
    H.append("std::span<const SenderInfo> all_senders();")
    H.append("")
    H.append("}  // namespace fc::net")
    C.append("namespace {")
    C.append("constexpr SenderInfo kSenders[] = {")
    for fn, name, conn, slot, fname in table:
        C.append(f"  {{{fn}, msg::{name}::kOpcode, {'true' if conn == 'login' else 'false'}, {slot}, {cpp_str(fname)}}},")
    C.append("};")
    C.append("}  // namespace")
    C.append("std::span<const SenderInfo> all_senders() { return kSenders; }")
    C.append("")
    C.append("}  // namespace fc::net")
    return "\n".join(H) + "\n", "\n".join(C) + "\n", len(table)


def write_if_changed(path: Path, text: str):
    path.parent.mkdir(parents=True, exist_ok=True)
    if path.exists() and path.read_text(encoding="utf-8") == text:
        return False
    path.write_text(text, encoding="utf-8", newline="\n")
    return True


def main(argv=None):
    ap = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    ap.add_argument("--catalog", type=Path, default=ROOT / "data/protocol/messages.json")
    ap.add_argument("--overrides", type=Path, default=ROOT / "data/protocol/layout_overrides.json")
    ap.add_argument("--senders", type=Path, default=ROOT / "data/protocol/senders.json")
    ap.add_argument("--out", type=Path, help="output root; files go to <out>/fl_network/generated/")
    ap.add_argument("--check", action="store_true", help="validate the inputs and print a summary")
    ap.add_argument("--dump-layouts", action="store_true", help="print opcode, name and layout per message")
    a = ap.parse_args(argv)
    try:
        cat, msgs = load_messages(a.catalog, a.overrides)
        senders = json.loads(a.senders.read_text(encoding="utf-8"))
        mh, mc = gen_messages(cat, msgs)
        sh, sc, nsend = gen_senders(senders, msgs)
    except GenError as exc:
        print(f"gen_messages: error: {exc}", file=sys.stderr)
        return 1
    if a.dump_layouts:
        for m in msgs:
            print(f"0x{m.opcode:04X} {m.name}: {to_layout_string(m.nodes, with_off=True)}")
    if a.check or a.dump_layouts:
        n_ovr = sum(m.overridden for m in msgs)
        n_reg = sum(1 for m in msgs if (m.raw.get("addr") or {}).get("handler"))
        print(f"gen_messages: {len(msgs)} messages ({n_reg} registered with a handler, {n_ovr} with an override "
              f"layout), {nsend} senders: OK")
    if a.out:
        gen = a.out / "fl_network" / "generated"
        changed = [p.name for p, t in ((gen / "messages.h", mh), (gen / "messages.cpp", mc),
                                       (gen / "senders.h", sh), (gen / "senders.cpp", sc)) if write_if_changed(p, t)]
        print(f"gen_messages: {len(msgs)} messages, {nsend} senders -> {gen}"
              + (f" (updated: {', '.join(changed)})" if changed else " (unchanged)"))
    if not (a.out or a.check or a.dump_layouts):
        ap.error("nothing to do: give --out, --check or --dump-layouts")
    return 0


if __name__ == "__main__":
    sys.exit(main())

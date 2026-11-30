"""Check explicit actor-cell writes and the width of reviewed row aliases."""
from __future__ import annotations
from dataclasses import dataclass
from pathlib import Path
import re

ROOT = Path(__file__).resolve().parents[2]
ALIASES = {"actors.c": {"t"}, "game.c": {"t"}, "sector.c": {"data"},
           "premap.c": set(), "gamedef.c": set()}
TOKEN = re.compile(r'/\*.*?\*/|//[^\n]*|"(?:\\.|[^"\\])*"|\'(?:\\.|[^\'\\])*\'|'
                   r'[A-Za-z_]\w*|<<=|>>=|\+\+|--|[+*/%&|^=-]=|[^\s]', re.S)
ASSIGNMENTS = {"=", "+=", "-=", "*=", "/=", "%=", "<<=", ">>=", "&=", "|=", "^="}

@dataclass
class Mutation:
    start: int
    end: int
    expression: str
    operation: str
    line: int


def scan(source: str, aliases: set[str]):
    tokens = [(m.group(), m.start(), m.end()) for m in TOKEN.finditer(source)
              if not m.group().startswith(("/*", "//"))]
    result = []
    for i, (name, start, _) in enumerate(tokens):
        dimensions = 2 if name == "hittype" else 1 if name in aliases else 0
        if not dimensions:
            continue
        j = i+1
        for _ in range(dimensions):
            if j >= len(tokens) or tokens[j][0] != "[":
                break
            depth = 1
            j += 1
            while j < len(tokens) and depth:
                depth += (tokens[j][0] == "[") - (tokens[j][0] == "]")
                j += 1
        else:
            operation = tokens[j][0] if j < len(tokens) else ""
            if operation in ASSIGNMENTS or operation in {"++", "--"}:
                pass
            elif i and tokens[i-1][0] in {"++", "--"}:
                operation = tokens[i-1][0]
            else:
                continue
            end = tokens[j-1][2]
            result.append(Mutation(start, end, source[start:end], operation, source.count("\n", 0, start)+1))
    return result


def long_storage(source: str, aliases: set[str]):
    """Return line numbers of long declarations of hittype or its reviewed row aliases."""
    alias_names = "|".join(sorted(aliases))
    names = r"\s+hittype\b"
    if alias_names:
        names += rf"|\s*\*\s*(?:const\s+)?(?:{alias_names})\s*(?=[;=,])"
    pattern = re.compile(rf"\blong(?:\s+int)?(?:{names})")
    code = TOKEN.sub(lambda m: re.sub(r"[^\n]", " ", m.group())
                     if m.group().startswith(("/*", "//", '"', "'")) else m.group(), source)
    return [source.count("\n", 0, m.start()) + 1 for m in pattern.finditer(code)]


def check():
    failures = []
    for filename, aliases in ALIASES.items():
        path = ROOT / "source/lameduke/game" / filename
        source = path.read_bytes().decode("latin-1")
        failures.extend(f"{filename}:{m.line}: raw actor mutation: {m.expression} {m.operation}"
                        for m in scan(source, aliases))
        failures.extend(f"{filename}:{line}: actor cells and row aliases require int32_t"
                        for line in long_storage(source, aliases))
        # The sole historical bulk restore has an explicit unknown-origin boundary.
        bulk = re.findall(r'\bread\s*\(\s*fil\s*,\s*hittype\s*,\s*sizeof\(hittype\)\s*\)', source)
        if bulk and (filename != "game.c" or len(bulk) != 1 or
                     "ld_actor_legacy_read_result(read(fil, hittype, sizeof(hittype)))" not in source):
            failures.append(filename+": unclassified raw actor restore")
        names = "|".join(sorted({"hittype", *aliases}))
        if re.search(r'\b(?:memcpy|memmove|memset|clearbuf|fill_dwords)\s*\(\s*&?(?:'+names+r')\b', source):
            failures.append(filename+": unaudited actor bulk mutation")
    return failures


if __name__ == "__main__":
    errors = check()
    if errors:
        raise SystemExit("\n".join(errors))
    print("actor write audit passed: fixed-width aliases, explicit writes and legacy restore boundary")

"""Check explicit actor-cell writes and the width of reviewed row aliases."""
from __future__ import annotations
from dataclasses import dataclass
from pathlib import Path
import re

ROOT = Path(__file__).resolve().parents[2]
ALIASES = {"actors.c": {"t"}, "game.c": {"t"}, "sector.c": {"data"},
           "premap.c": set(), "gamedef.c": set(), "savegame.c": set()}
TOKEN = re.compile(r'/\*.*?\*/|//[^\n]*|"(?:\\.|[^"\\])*"|\'(?:\\.|[^\'\\])*\'|'
                   r'[A-Za-z_]\w*|<<=|>>=|\+\+|--|[+*/%&|^=-]=|[^\s]', re.S)
ASSIGNMENTS = {"=", "+=", "-=", "*=", "/=", "%=", "<<=", ">>=", "&=", "|=", "^="}
BULK_DESTINATION = {
    "read": 1, "_read": 1, "pread": 1, "ReadFile": 1, "fread": 0, "fread_s": 0,
    "memcpy": 0, "memmove": 0, "memset": 0, "clearbuf": 0, "fill_dwords": 0,
}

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


def bulk_writes(source: str, aliases: set[str]):
    """Find bulk calls whose destination uses the table or a reviewed row alias."""
    targets = {"hittype", *aliases}
    tokens = [m for m in TOKEN.finditer(source) if not m.group().startswith(("/*", "//"))]
    for i, token in enumerate(tokens[:-1]):
        name = token.group()
        if name not in BULK_DESTINATION or tokens[i+1].group() != "(":
            continue
        destination = BULK_DESTINATION[name]
        argument, depth = 0, 0
        for item in tokens[i+2:]:
            value = item.group()
            if depth == 0 and value == ")":
                break
            if depth == 0 and value == ",":
                if argument == destination:
                    break
                argument += 1
            elif argument == destination and value in targets:
                yield source.count("\n", 0, token.start()) + 1, name
                break
            depth += (value in {"(", "[", "{"}) - (value in {")", "]", "}"})


def check():
    failures = []
    for filename, aliases in ALIASES.items():
        path = ROOT / "source/lameduke/reference/game" / filename
        source = path.read_bytes().decode("latin-1")
        failures.extend(f"{filename}:{m.line}: raw actor mutation: {m.expression} {m.operation}"
                        for m in scan(source, aliases))
        failures.extend(f"{filename}:{line}: actor cells and row aliases require int32_t"
                        for line in long_storage(source, aliases))
        failures.extend(f"{filename}:{line}: raw actor bulk mutation via {name}"
                        for line, name in bulk_writes(source, aliases))
    return failures


if __name__ == "__main__":
    errors = check()
    if errors:
        raise SystemExit("\n".join(errors))
    print("actor write audit passed: fixed-width aliases and explicit writes")

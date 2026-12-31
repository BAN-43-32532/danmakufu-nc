"""Generate private translation units for dnc_parser_bench before its build.

Only the benchmark executable links the probes. Regenerate after changing
frontend.cpp or host.cpp, including when checking out the baseline.
"""
from pathlib import Path
import re

root = Path(__file__).resolve().parents[1]
out = root / "build/probe"
out.mkdir(exist_ok=True, parents=True)


def insert(source, pattern, code):
    matches = list(re.finditer(pattern, source, re.MULTILINE))
    if len(matches) != 1:
        raise ValueError(f"Expected a unique probe location: {pattern}")
    position = matches[0].start()
    return source[:position] + code + source[position:]


def instrument(unit, anchor, phase, extra=""):
    source = (root / f"engine/script/{unit}.cpp").read_text(encoding="utf-8")
    header = 'extern "C++" auto parser_mark(unsigned, bool) noexcept -> void;\n'
    source = insert(source, r"^namespace engine::script \{", header)
    code = f"""{extra}
    parser_mark({phase},true);
    struct Measure {{ ~Measure() {{ parser_mark({phase},false); }} }} measure;
"""
    return insert(source, anchor, code)


host = instrument("host", r"^  Expanded +out;", 0)
front = (root / "engine/script/frontend.cpp").read_text(encoding="utf-8")
if "class Scanner {" in front:
    # Scope walks and emission are interleaved. Time an isolated linear scan,
    # outside the inclusive frontend interval and its allocation probe.
    front = instrument("frontend", r"^  Scanner +lex\(source.data\(\)", 1, """
    parser_mark(2,true);
    {
      Scanner probe(source.data(),source.data()+source.size(),dialect_.syntax);
      do { probe.advance(); } while(probe.next!=tk_end && probe.next!=tk_invalid);
    }
    parser_mark(2,false);
    """)
else:
    front = instrument("frontend", r"^  NativeLease +base\{", 1)
    front = insert(front, r"^  TokenStream +stream\{", "  parser_mark(2,true);\n")
    front = insert(front, r"^  TokenCursor +lex\{", "  parser_mark(2,false);\n")

for name, text in (("frontend", front), ("host", host)):
    (out / f"{name}.cpp").write_text(text, encoding="utf-8", newline="\n")

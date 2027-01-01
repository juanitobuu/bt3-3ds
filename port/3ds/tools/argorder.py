"""The order call arguments are evaluated in, as the game's compiler does it; C leaves it open and GCC for ARM differs.

The game depends on it: in  MapReact(chr, GetOfHit(hit, &chr, &kind)->react, kind)  the inner call fills in `chr` and
`kind`, which have to be read after it. Arguments that contain a call or another side effect go first, from right to
left, then the plain ones:
    f(a, g(), h())   ->   ({ __auto_type _o2 = (h()); __auto_type _o1 = (g()); f(a, _o1, _o2); })
(The PC port has libclang do this, port/tools/ptr32.py pass 3. This one reads the preprocessed text by itself.)
"""
import re

NOT_CALLS = {"if", "while", "for", "switch", "return", "sizeof", "defined", "__typeof__", "typeof", "__attribute__", "asm", "__asm__",
             "__alignof__", "_Alignof", "do", "else", "case", "__extension__"}
LITERAL = re.compile(r'"(?:\\.|[^"\\\n])*"|\'(?:\\.|[^\'\\\n])*\'|^#[^\n]*', re.M)
CALL = re.compile(r"\b([A-Za-z_]\w*)\s*\(")
SIDE = re.compile(r"\+\+|--|(?<![=!<>])=(?!=)|<<=|>>=")
MARKER = re.compile(r"\n#[^\n]*(?=\n|$)")  # the preprocessor's line markers: not inside a line
PAIR = {"(": ")", "[": "]", "{": "}"}


def matching(text, i):
    """Index of the bracket that closes the one at i (literals are blanked in text)."""
    depth = 0
    for m in re.compile(r"[()\[\]{}]").finditer(text, i):
        depth += 1 if m[0] in PAIR else -1
        if depth == 0:
            return m.start()
    raise ValueError("unbalanced brackets")


def effects(plain):
    return SIDE.search(plain) or any(m[1] not in NOT_CALLS for m in CALL.finditer(plain))


class Orderer:
    def __init__(self):
        self.count = 0

    def rewrite(self, text, plain):
        """text with its calls rewritten; plain is the same text with the literals blanked out."""
        out, at, i = [], 0, 0
        opening = re.compile(r"\(")
        while True:
            m = opening.search(plain, i)
            if m is None:
                break
            o = m.start()
            before = plain[at:o].rstrip()
            name = re.search(r"([A-Za-z_]\w*)$", before)
            call = (name and name[1] not in NOT_CALLS and not name[1].startswith("__builtin")) or before.endswith("]")
            c = matching(plain, o)
            if not call or not effects(plain[o + 1:c]):
                if call or not effects(plain[o + 1:c]):
                    i = c + 1  # nothing in it to change
                else:
                    i = o + 1  # look inside the brackets
                continue
            spans, start, depth = [], o + 1, 0
            for k in range(o + 1, c + 1):
                ch = plain[k]
                if (ch == "," and depth == 0) or k == c:
                    spans.append((start, k))
                    start = k + 1
                elif ch in PAIR:
                    depth += 1
                elif ch in ")]}":
                    depth -= 1
            args = [MARKER.sub(" ", self.rewrite(text[s:e], plain[s:e])) for s, e in spans]
            busy = [bool(effects(plain[s:e])) for s, e in spans]
            # where the called expression starts: a plain name, or name->member[index] and the like
            f = re.search(r"[A-Za-z_][\w\s]*(?:(?:->|\.)\s*\w+\s*|\[[^\[\]();,]*\]\s*)*$", plain[at:o])
            if len(args) < 2 or f is None or re.search(r"\w\s+\w", f[0]) and not re.match(r"(return|else|case)\b", f[0]):
                out.append(text[at:o + 1] + ",".join(args) + ")")
                at = i = c + 1
                continue
            b = at + f.start() + (re.match(r"(?:(?:return|else|case)\s+)*", f[0]).end())
            decl = ""
            for n in reversed(range(len(args))):
                if busy[n]:
                    self.count += 1
                    decl += f"__auto_type _o{self.count} = ({args[n].strip()}); "
                    args[n] = f"_o{self.count}"
            out.append(text[at:b] + "({ " + decl + text[b:o] + "(" + ", ".join(a.strip() for a in args) + "); })")
            at = i = c + 1
        out.append(text[at:])
        return "".join(out)


def transform(text):
    plain = LITERAL.sub(lambda m: " " * len(m[0]), text)
    o, out, at = Orderer(), [], 0
    for m in re.finditer(r"\)\s*(?:\n\s*)*\{", plain):  # the bodies of functions
        b = m.end() - 1
        if b < at or plain.count("{", at, b) != plain.count("}", at, b):
            continue
        e = matching(plain, b)
        out.append(text[at:b] + o.rewrite(text[b:e + 1], plain[b:e + 1]))
        at = e + 1
    out.append(text[at:])
    return "".join(out), o.count

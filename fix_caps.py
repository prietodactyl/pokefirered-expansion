import re, pathlib, sys, difflib
EXCEPTIONS = {"HP","PP","TM","HM","PC","EXP","GBA","GB","TV","CD","ID","OK","VS","PKMN","START","SELECT"}
WORD_RE = re.compile(r"[A-ZÁÉÍÓÚÑÜé]{2,}")
def is_all_caps(w):
    core = w.replace("é","").replace("É","")
    if len(core) < 2:
        return False
    if any(c.islower() and c not in "é" for c in w):
        return False
    return core.isupper()
def fix_text(s):
    def repl(m):
        w = m.group(0)
        if w.upper().replace("É","E") in [e.replace("É","E") for e in EXCEPTIONS]:
            return w
        if not is_all_caps(w):
            return w
        low = w.lower()
        return low[0].upper() + low[1:]
    parts = re.split(r"(\{[^}]+\})", s)
    out = []
    for p in parts:
        if p.startswith("{"):
            out.append(p)
        else:
            out.append(WORD_RE.sub(repl, p))
    return "".join(out)
def fix_file(path):
    text = path.read_text(encoding="utf-8", errors="ignore")
    def repl_underscore(m):
        return m.group(1) + fix_text(m.group(2)) + m.group(3)
    new = text
    new = re.sub(r'(?<!_)(_\(\s*")([^"]*?)(")', repl_underscore, new)
    new = re.sub(r'(COMPOUND_STRING\(\s*")([^"]*?)(")', repl_underscore, new)
    new = re.sub(r'(\.string\s+")([^"]*?)(")', lambda m: m.group(1) + fix_text(m.group(2)) + m.group(3), new)
    return text, new
if __name__ == "__main__":
    dry = "--dry" in sys.argv
    targets = [a for a in sys.argv[1:] if a != "--dry"]
    for t in targets:
        p = pathlib.Path(t)
        old, new = fix_file(p)
        if old != new:
            print(f"=== {t} ===")
            diff = list(difflib.unified_diff(old.splitlines(), new.splitlines(), lineterm=""))
            print("\n".join(diff[:60]))
            if not dry:
                p.write_text(new, encoding="utf-8")
                print("APLICADO")
        else:
            print(f"{t}: sin cambios")

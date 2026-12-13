"""Check PUDForge's UI text against the text rules it takes from StarDraft (docs/STARDRAFT_PARITY.md: UX-22, UX-60,
UX-66, SHL-107, SHL-108).

Usage: python -I scripts/ui_text_lint.py [--repo DIR] [--baseline FILE] [--warnings] [--dump FILE]

The script reads the new program (src/PUDForgeApp) and finds the strings that users see by the call they are in:
status messages (App::status), log lines, labels and section heads of forms, tooltips, empty states, buttons, titles
and message boxes. A violation that is in the baseline (scripts/ui_text_lint_baseline.txt) is an accepted exception;
the exit code is 1 when a violation is not in it. The lexer is StarDraft's tools/ui_text_lint.py's.

The rules:
- status: a message has no full stop when it is one sentence, and no "..." (UX-66); it starts with a past-tense verb
  ("Saved the map"), which --warnings checks (an instruction or a refusal is a status message too).
- empty: an empty list says "None" (UX-22).
- label, section, button, title, menu: no full stop; a label or section head has no colon at its end.
- tooltip: one sentence has no full stop.
- every text: no "!" after a word, no "e.g." or "etc.", no double space after a full stop.
"""
import argparse
import json
import re
import sys
from pathlib import Path

if hasattr(sys.stdout, "reconfigure"):
    sys.stdout.reconfigure(encoding="utf-8")

ESC = {"n": "\n", "t": "\t", "r": "\r", "0": "", "\\": "\\", '"': '"', "'": "'"}


def unescape(s):
    out, i = [], 0
    while i < len(s):
        c = s[i]
        if c == "\\" and i + 1 < len(s):
            d = s[i + 1]
            if d in ESC:
                out.append(ESC[d]); i += 2; continue
            if d == "x":
                m = re.match(r"[0-9a-fA-F]+", s[i + 2:])
                if m:
                    out.append(chr(int(m.group(0), 16))); i += 2 + len(m.group(0)); continue
            if d == "u":
                out.append(chr(int(s[i + 2:i + 6], 16))); i += 6; continue
            out.append(d); i += 2; continue
        out.append(c); i += 1
    return "".join(out)


def lex(src, rel):
    """Literals with their call stack. A small C++ lexer: skips comments and preprocessor lines, joins
    adjacent literals, and keeps a stack of open calls with the argument index."""
    lines = src.split("\n")
    i, n, line = 0, len(src), 1
    stack, recs = [], []
    last_ident = ""
    pending = None

    def flush():
        nonlocal pending
        if pending:
            recs.append(pending)
            pending = None

    while i < n:
        c = src[i]
        if c == "\n":
            line += 1; i += 1; continue
        if src.startswith("//", i):
            j = src.find("\n", i); i = n if j < 0 else j; continue
        if src.startswith("/*", i):
            j = src.find("*/", i + 2); line += src.count("\n", i, j); i = j + 2; continue
        if c == "#" and src[src.rfind("\n", 0, i) + 1:i].strip() == "":
            j = src.find("\n", i)
            while j > 0 and src[j - 1] == "\\":
                j = src.find("\n", j + 1)
            if j < 0:
                j = n
            line += src.count("\n", i, j); i = j; continue
        m = re.match(r'(L|u8|u|U)?(R)?"', src[i:i + 4])
        if m and (i == 0 or not (src[i - 1].isalnum() or src[i - 1] == "_")):
            pre, raw = m.group(1) or "", bool(m.group(2))
            start_line = line
            i += len(m.group(0))
            if raw:
                d = src.find("(", i); delim = src[i:d]; end = src.find(")" + delim + '"', d)
                val = src[d + 1:end]; line += val.count("\n"); i = end + len(delim) + 2
            else:
                j = i
                while src[j] != '"':
                    j += 2 if src[j] == "\\" else 1
                val = unescape(src[i:j]); i = j + 1
            if pending and pending["_adj"]:
                pending["text"] += val
            else:
                flush()
                ctx = [dict(s, snip=src[s["pos"]:i]) for s in stack if s["kind"] == "("]
                pending = {"file": rel, "line": start_line, "wide": pre == "L", "text": val, "stack": ctx,
                           "callee": ctx[-1]["name"] if ctx else "", "src": lines[start_line - 1].strip()}
            k = i
            while k < n and src[k] in " \t\r\n":
                k += 1
            pending["_adj"] = bool(re.match(r'(L|u8)?"', src[k:k + 3]))
            if not pending["_adj"]:
                flush()
            continue
        if c == "'":
            j = i + 1
            while src[j] != "'":
                j += 2 if src[j] == "\\" else 1
            i = j + 1; continue
        if c.isalpha() or c == "_":
            m = re.match(r"[A-Za-z_][A-Za-z0-9_]*(::[A-Za-z_][A-Za-z0-9_]*)*", src[i:])
            last_ident = m.group(0).split("::")[-1]; i += len(m.group(0)); continue
        if c in "([{":
            stack.append({"kind": c, "name": last_ident if c == "(" else "", "arg": 0, "pos": i})
        elif c in ")]}":
            if stack:
                stack.pop()
        elif c == "," and stack:
            stack[-1]["arg"] += 1
        if not c.isspace() and c not in "<>":
            last_ident = ""
        i += 1
    flush()
    return recs


# --- What a string is: the call it is in ----------------------------------------------------------------------------

LOG_CALLS = {"log", "printf", "fprintf", "wprintf", "snprintf", "OutputDebugStringW", "OutputDebugStringA"}
NON_UI_CALLS = {"number", "setNumber", "text", "setText", "list", "set", "remove", "find", "rfind", "starts_with",
                "ends_with", "compare", "getenv", "defineCommand", "run", "commands", "openUrl", "request", "jsonMember",
                "jsonString", "readFile", "pathOf", "SDL_SetHint", "SDL_GetHint", "dlopen", "dlsym", "GetProcAddress",
                "LoadLibraryW", "showPanel", "togglePanel", "panel", "fopen", "httpRequest", "CFSTR", "byCode",
                "widen", "narrow", "add_match", "new_method_call", "readSetting", "is_signal", "strcmp"}
TITLE_CALLS = {"runDialog", "FloatingCard"}


def classify(stack, text, line_src):
    for s in reversed(stack):
        n, a = s["name"], s["arg"]
        if n in LOG_CALLS:
            return "log"
        if n == "status":
            return "status"
        if n in NON_UI_CALLS:
            return "nonui"
        if n == "setEmptyHint":
            return "empty"
        if n in ("addSection",):
            return "section"
        if n == "addRow":
            return "label" if a == 0 else "other"
        if n in ("addNote",):
            return "note"
        if n in ("ask", "message"):
            return "msgbox.title" if a == 0 else "msgbox.text" if a == 1 else "button"
        if n in TITLE_CALLS:
            return "title" if a == 1 or n == "FloatingCard" else "other"
        if n in ("setTip", "tip") or "Tip" in n or "tip" in n:
            return "tooltip"
        if n in ("Button", "CheckBox", "IconButton", "setTextFor"):
            return "button"
        if n in ("Label",):
            return "label.text"
        if n == "tr":
            continue
    if re.search(r"\btips?\b|\.tip\b|Tips?\[|tooltip", line_src):
        return "tooltip"
    return "other"


def looks_ui(t):
    s = t.strip()
    if len(s) < 2 or not re.search(r"[A-Za-z]{2}", s):
        return False
    if re.fullmatch(r"[\w.\-/\\:%*?<>|#+]+", s) and not s[:1].isupper():
        return False  # ids, paths, keys, settings
    if re.match(r"^(https?://|file:|\\\\|[A-Z]:\\)", s):
        return False
    if " " not in s and ("_" in s or "/" in s or re.fullmatch(r"[A-Z][a-z]+([A-Z][a-z0-9]+)+", s)):
        return False  # settings names, class names
    if "%" in s and " " not in s:
        return False
    return True


SKIP_FILES = {"src/PUDForgeApp/cli_render.cpp", "src/PUDForgeApp/crash.cpp", "src/PUDForgeApp/system_look.cpp",
              "src/PUDForgeApp/main.cpp", "src/PUDForgeApp/single_instance.cpp"}


def extract(repo):
    out = []
    app = repo / "src/PUDForgeApp"
    # (mods/: the Mod Project document and the Mods window, docs/MOD_PROJECTS.md)
    for p in sorted(app.glob("*.cpp")) + sorted(app.glob("*.h")) + sorted(app.glob("mods/*.cpp")) + sorted(app.glob("mods/*.h")):
        rel = str(p.relative_to(repo)).replace("\\", "/")
        if rel in SKIP_FILES:
            continue
        for r in lex(p.read_text(encoding="utf-8", errors="replace"), rel):
            if not r["wide"] or not looks_ui(r["text"]):
                continue
            surf = classify(r["stack"], r["text"], r["src"])
            if surf in ("log", "nonui"):
                continue
            out.append({"file": rel, "line": r["line"], "text": r["text"], "surface": surf})
    return out


# --- The checks ------------------------------------------------------------------------------------------------------

NO_STOP = {"label", "section", "button", "title", "msgbox.title", "empty"}
ONE_SENTENCE = {"status", "tooltip"}
PAST = re.compile(r"^(\w+ed|Made|Put|Cut|Set|Wrote|Found|Gave|Kept|Took|Sent|Read|Ran|Built|Undone|Redone|Drew|Chose|"
                  r"Left|Lost|Got|Began|Moved|Opened|New|Could|There|No|Nothing|Stopped|Every|Already)\b")


def sentences(t):
    return [s for s in re.split(r"(?<=[.?])\s+|\n+", t) if s.strip()]


def check(r):
    t, s = r["text"], r["surface"]
    v = []
    st = t.rstrip()
    ends_stop = bool(re.search(r"[A-Za-z0-9)\"']\.$", st)) and not st.endswith("..")
    continued = t.lstrip().startswith(".") or t.endswith(". ") or t[:1].islower() or t[:1] in " :(,"
    one = len(sentences(t.strip())) == 1 and not continued
    if ends_stop and ((s in NO_STOP) or (s in ONE_SENTENCE and one)):
        v.append("full-stop")
    if s == "status" and st.endswith("..."):
        v.append("three-dots")
    if s == "empty" and t.strip() != "None":
        v.append("empty-none")
    if s in ("label", "section") and st.endswith(":"):
        v.append("label-colon")
    if re.search(r"[A-Za-z)]!(\s|$)", t):
        v.append("exclamation")
    if re.search(r"\b(e\.g\.|etc\.)", t):
        v.append("eg-etc")
    if re.search(r"\.  [A-Z]", t):
        v.append("double-space")
    return v


def warnings(r):
    w = []
    if r["surface"] == "status" and not r["text"][:1].islower() and not PAST.match(r["text"].strip().lstrip("\"")):
        w.append("past-tense")
    return w


def key(check_name, r):
    return f'{check_name} | {r["file"]} | {r["text"].strip()[:120]!r}'


def load_baseline(path):
    keys = set()
    if not path.exists():
        return keys
    for line in path.read_text(encoding="utf-8").split("\n"):
        line = line.strip()
        if not line or line.startswith("#"):
            continue
        keys.add(line.rsplit(" | ", 1)[0] if line.count(" | ") >= 3 else line)
    return keys


def main():
    ap = argparse.ArgumentParser()
    ap.add_argument("--repo", default=str(Path(__file__).resolve().parent.parent))
    ap.add_argument("--baseline", default=None)
    ap.add_argument("--warnings", action="store_true")
    ap.add_argument("--dump", default=None)
    a = ap.parse_args()
    repo = Path(a.repo)
    base_path = Path(a.baseline) if a.baseline else repo / "scripts/ui_text_lint_baseline.txt"
    base = load_baseline(base_path)
    recs = extract(repo)
    if a.dump:
        Path(a.dump).write_text(json.dumps(recs, ensure_ascii=False, indent=0), encoding="utf-8")
    new, used = [], set()
    for r in recs:
        for c in check(r):
            k = key(c, r)
            if k in base:
                used.add(k)
            else:
                new.append((c, r))
    for c, r in new:
        print(f'{r["file"]}:{r["line"]}: {c} [{r["surface"]}] {r["text"].strip()[:140]!r}')
    if a.warnings:
        for r in recs:
            for w in warnings(r):
                print(f'warning: {r["file"]}:{r["line"]}: {w} [{r["surface"]}] {r["text"].strip()[:140]!r}')
    for k in sorted(base - used):
        print(f"note: baseline entry not used: {k}")
    print(f"ui_text_lint: {len(recs)} strings, {len(new)} new violations, {len(used)} baseline exceptions used")
    return 1 if new else 0


if __name__ == "__main__":
    sys.exit(main())

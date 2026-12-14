"""Check PUDForge's UI text against StarDraft's text rules (StarDraft's docs/dev/PRINCIPLES.md, "Text"; here
docs/UI_TEXT.md), with its checks (StarDraft's tools/ui_text_lint.py) and the game's words in place of StarCraft's.

Usage: python -I scripts/ui_text_lint.py [--repo DIR] [--baseline FILE] [--warnings] [--dump FILE]

The script reads the new program (src/PUDForgeApp) and finds the strings that users see by the call they are in:
status messages (App::status), log lines, labels and section heads of forms, tooltips, empty states, buttons, titles
and message boxes. A violation that is in the baseline (scripts/ui_text_lint_baseline.txt) is an accepted exception;
the exit code is 1 when a violation is not in it. The lexer is StarDraft's tools/ui_text_lint.py's.

The rules are docs/UI_TEXT.md's. The checks that fail the run: sentence case on names (menus, buttons, titles,
section heads), "\u2026" and never "...", no full stop on a name or a one-sentence tooltip or status, the last full
stop when there are two sentences, no colon after a label, "None" for an empty list, and the banned words, spellings,
contractions, filler and terms. --warnings adds the criteria that need judgement: a name over its word budget, an
article or a clause in a name, a semicolon, two colons, passive voice, a status that does not start with a past-tense
verb.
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
                "widen", "narrow", "add_match", "new_method_call", "readSetting", "is_signal", "strcmp", "menuGapBefore",
                "commandTip", "canRun", "isChecked"}
TITLE_CALLS = {"runDialog", "FloatingCard"}


def classify(stack, text, line_src):
    for s in reversed(stack):
        n, a = s["name"], s["arg"]
        if n in ("defineCommand", "def"):
            return "menu" if a == 1 else "nonui"
        if n == "commandWhyNot":
            return "tooltip"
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
            if not looks_ui(r["text"]):
                continue
            surf = classify(r["stack"], r["text"], r["src"])
            # A narrow literal is UI text only where the command table takes it: a command's name, why it cannot run.
            if not r["wide"] and surf not in ("menu", "tooltip") or (not r["wide"] and surf == "tooltip" and
                                                                     not any(f["name"] == "commandWhyNot" for f in r["stack"])):
                continue
            if surf in ("log", "nonui"):
                continue
            out.append({"file": rel, "line": r["line"], "text": r["text"], "surface": surf})
    return out


# --- The checks ------------------------------------------------------------------------------------------------------

# Proper nouns, the game's names and key names keep their capitals in sentence case.
PROPER = set("""PUDForge StarDraft RuneFoundry Warcraft II Remastered Battle.net Edition War2Combat Blizzard GitHub Discord Windows macOS Linux Explorer Finder Human Humans Orc Orcs Ctrl Shift Alt Space Del Esc
Enter Tab Backspace Home End PgUp PgDn Insert F1 F2 F3 F4 F5 F6 F7 F8 F9 F10 F11 F12 Cmd Player PUD PNG HD OK UAC SHA
Warden I Forest Winter Wasteland Swamp AI Rez Art Gold Mine Oil Patch""".split())
SMALL = set("a an the and or of in on at to for by with from as is are vs nor but into per".split())
TITLE_SURFACES = {"menu", "button", "title", "msgbox.title", "section"}
NO_STOP = {"menu", "label", "section", "button", "title", "msgbox.title", "empty"}
ONE_SENTENCE = {"status", "tooltip"}
BANNED = ["may", "should", "whether", "can't", "unable", "please", "simply", "utilize", "in order to"]
UK = (r"\b(colour\w*|behaviour\w*|centre\w*|grey\w*|cancelled|cancelling|licence|organis\w+|recognis\w+|initialis\w+|"
      r"favourite\w*|analys(e|ed|ing)|neighbour\w*)\b")
FILLER = ["just", "successfully", "currently", "note that", "be able to", "basically", "very"]
CONTRACTION = (r"(?i)\b\w+(n['’]t|['’](re|ll|ve|m|d))\b|\b(it|that|there|here|what|let|who|where)['’]s\b")
SELF = r"\b([Ww]e|[Oo]urs?|us)\b|(^|[\s(])I\s+[a-z]"
# The Terms table. "Erase" stays as the eraser tool's name; "scenario" is the game's own word for a campaign map here.
TERMS = {
    "pick": r"(?i)\bpick(s|ed|ing)?\b",
    "choose": r"(?i)\b(choose|chooses|chose|chosen|choosing)\b",
    "compile": r"(?i)\bcompil(e|es|ed|ing|er|ation)\b",
    "erase": r"(?i:\beras(es|ed|ing)\b)|\berase\b",
    "failed": r"(?i)\b(failed|fails to|fail to)\b",
}
ERROR_WORDS = r"(?i)\b(something went wrong|an error occurred|wrong input|oops)\b"
GENERIC_TITLES = {"Error", "Warning", "PUDForge", "Information", "Info", "Notice", "Message", "Question", "Confirm", "Alert"}
PASSIVE = (r"\b(is|are|was|were|be|been|being|gets|get)\s+(\w+ly\s+)?(\w+ed|built|made|shown|given|done|kept|set|put|"
           r"sent|read|written|hidden|taken|seen|known|found|run|chosen|drawn)\b")
PAST = re.compile(r"^(\w+ed|Made|Put|Cut|Set|Wrote|Found|Gave|Kept|Took|Sent|Read|Ran|Built|Undone|Redone|Drew|Chose|"
                  r"Left|Lost|Got|Began|Moved|Opened|New|Could|There|No|Nothing|Stopped|Every|Already)\b")


def clean(t):  # a menu or button text without access key, shortcut and ellipsis
    t = t.split("\t")[0].replace("&&", "\0").replace("&", "").replace("\0", "&")
    return t.strip().rstrip(".…").strip()


def is_title_case(t):
    words = re.findall(r"[A-Za-z][A-Za-z'’.-]*", re.sub(r"\([^)]*\)", "", clean(t)))
    if len(words) < 2:
        return False
    rest = [w for w in words[1:] if w.lower() not in SMALL and not w.isupper() and w.rstrip(".") not in PROPER
            and not re.search(r"[a-z][A-Z]", w) and not re.match(r"^[A-Z]\.", w)]
    return bool(rest) and any(w[0].isupper() for w in rest)


def sentences(t):
    return [s for s in re.split(r"(?<=[.?])\s+|\n+", t) if s.strip()]


def check(r):
    """The violations of one string: a list of check names."""
    t, s = r["text"], r["surface"]
    v = []
    if "..." in t:
        v.append("three-dots")
    if re.search(r"[A-Za-z)]!(\s|$)", t):
        v.append("exclamation")
    if re.search(r"\b(Note|Tip|Important|Hint):", t):
        v.append("note-label")
    for w in BANNED:
        if re.search(r"(?<![\w.])" + re.escape(w) + r"(?![\w'])", t, re.I):
            v.append("word:" + w)
    if re.search(r"\b(e\.g\.|etc\.|i\.e\.)", t):
        v.append("eg-etc")
    if re.search(UK, t, re.I):
        v.append("uk-spelling")
    if s in TITLE_SURFACES and is_title_case(t):
        v.append("title-case")
    st = t.rstrip()
    ends_stop = bool(re.search(r"[A-Za-z0-9)\"']\.$", st)) and not st.endswith("..")
    continued = t.lstrip().startswith(".") or t.endswith(". ") or t[:1].islower() or t[:1] in " :(,"
    one = len(sentences(t.strip())) == 1 and not continued
    if ends_stop and ((s in NO_STOP) or (s in ONE_SENTENCE and one)):
        v.append("full-stop")
    if s == "empty" and t.strip() != "None":
        v.append("empty-none")
    if s in ("label", "section") and st.endswith(":"):
        v.append("label-colon")
    if re.search(r"\s&\s", t):
        v.append("ampersand")
    plain = t.replace("&&", "\0").replace("&", "").replace("\0", "&")
    if re.search(CONTRACTION, plain):
        v.append("contraction")
    if re.search(SELF, plain):
        v.append("we-our-i")
    for w in FILLER:
        if re.search(r"(?<![\w.])" + re.escape(w) + r"(?![\w'])", plain, re.I):
            v.append("filler:" + w)
    for name, pat in TERMS.items():
        if re.search(pat, plain):
            v.append("term:" + name)
    if re.search(ERROR_WORDS, plain):
        v.append("error-words")
    if re.search(r"\w\(s\)", plain):
        v.append("plural-s")
    if s == "msgbox.title" and clean(t) in GENERIC_TITLES:
        v.append("generic-title")
    if s == "button" and clean(t) in ("Yes", "No"):
        v.append("yes-no-button")
    if re.search(r"\.  [A-Z]", t):
        v.append("double-space")
    if (re.search(r"[a-z0-9)\"']\.\s+[A-Z]|^\.\s+[A-Z]", t.strip("\r\n"))
            and re.search(r"[A-Za-z0-9)\"']$", t) and not re.search(r"[.?!:…][)\"']$", t) and "\t" not in t and "%" not in t[-3:]):
        v.append("last-stop")
    return v


def warnings(r):
    t, s, w = r["text"], r["surface"], []
    if s == "status" and not t[:1].islower() and not PAST.match(t.strip().lstrip("\"")):
        w.append("past-tense")
    if re.search(PASSIVE, t):
        w.append("passive")
    c = clean(t)
    n = len(re.findall(r"[A-Za-z0-9']+", c))
    if s in ("menu", "button", "label", "section", "title", "msgbox.title") and n <= 9 and not re.search(r"[.:;]", c):
        if n > (4 if s == "menu" else 3):
            w.append("name-budget")
        if re.search(r"\b(the|a|an)\b", c, re.I):
            w.append("name-article")
        if re.search(r"\b(that|which|where|when|can|is|are|does)\b", c):
            w.append("name-clause")
    elif s not in ("nonui", "log"):
        if ";" in t and "*." not in t:
            w.append("semicolon")
        if len(re.findall(r": ", t)) >= 2:
            w.append("two-colons")
        if n > 25 and s in ("tooltip", "status"):
            w.append("sentence-budget")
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

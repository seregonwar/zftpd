#!/usr/bin/env python3
"""Check web/js/lang against the sentences used by the web page.

Fails when a translation is missing, no longer used, or has other {0} markers
than the English sentence. With --list, prints every sentence to translate.
"""

from html.parser import HTMLParser
from pathlib import Path
import json
import re
import sys

ROOT = Path(__file__).resolve().parent.parent
WEB = ROOT / "web"
STRING = r"'((?:[^'\\\n]|\\.)*)'"
# Names that read the same in every language.
SAME = {"zftpd", "/"}


def unquote(text):
    return json.loads('"' + text.replace("\\'", "'").replace('"', '\\"') + '"')


class Page(HTMLParser):
    """Collects the texts that translatePage() in i18n.js looks at."""

    def __init__(self):
        super().__init__()
        self.found, self.body, self.skip = set(), False, False

    def handle_starttag(self, tag, attrs):
        self.body = self.body or tag == "body"
        self.skip = tag == "script"
        self.found |= {v for k, v in attrs if k in ("title", "aria-label", "placeholder")}

    def handle_endtag(self, tag):
        self.skip = False

    def handle_data(self, data):
        if self.body and not self.skip and data.strip():
            self.found.add(data.strip())


def used():
    page = Page()
    page.feed((WEB / "index.html").read_text(encoding="utf-8"))
    found = page.found - SAME
    for path in (WEB / "js").glob("*.js"):
        source = re.sub(r"/\*.*?\*/", "", path.read_text(encoding="utf-8"), flags=re.S)
        found |= {unquote(s) for s in re.findall(r"\bT\(" + STRING + r"\s*[,)]", source)}
        for one, many in re.findall(r"ZF\.plural\([^,]+, " + STRING + "(?:, " + STRING + ")?", source):
            found |= {"{0} " + unquote(one), "{0} " + unquote(many or one + "s")}
    return found


def main():
    sys.stdout.reconfigure(encoding="utf-8")
    sentences = used()
    if "--list" in sys.argv:
        print("\n".join(sorted(sentences)))
        return 0
    daemon = "\n".join(p.read_text(encoding="utf-8", errors="replace")
                       for p in (ROOT / "src").rglob("*.c*"))
    problems = 0
    languages = sorted((WEB / "js" / "lang").glob("*.js"))
    scripts = (WEB / "index.html").read_text(encoding="utf-8")
    for path in languages:
        errors = []
        if f'src="js/lang/{path.name}"' not in scripts:
            errors.append("not loaded by index.html")
        words = {}
        for key, value in re.findall(r"^\s*" + STRING + r":\s*" + STRING + ",?$",
                                     path.read_text(encoding="utf-8"), re.M):
            key = unquote(key)
            if key in words:
                errors.append(f"twice: {key}")
            words[key] = unquote(value)
        errors += [f"missing: {s}" for s in sorted(sentences - words.keys())]
        for key, value in words.items():
            # Messages of the daemon are sentences too: they reach T() as they are.
            if key not in sentences and '"' + key.replace('"', '\\"') + '"' not in daemon:
                errors.append(f"not used: {key}")
            if sorted(re.findall(r"\{\d\}", key)) != sorted(re.findall(r"\{\d\}", value)):
                errors.append(f"markers differ: {key}")
        for error in errors:
            print(f"{path.name}: {error}")
        print(f"{path.name}: {len(words)} sentences, {len(errors)} problems")
        problems += len(errors)
    return 1 if problems or not languages else 0


if __name__ == "__main__":
    sys.exit(main())

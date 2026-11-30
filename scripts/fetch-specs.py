#!/usr/bin/env python3
"""Download the specifications in scripts/specs.manifest into specs/.

Each file is checked against its SHA-256 before it is written.  A file
that is present and correct is not downloaded again.  A file with a wrong
hash is removed, with its text copy.  For each HTML file, the script also
writes a plain-text copy (<name>.txt), so that the text can be searched.

Usage: scripts/fetch-specs.py [OUTPUT_DIR]   (default: specs/)
Exit status: 0 when each file is correct, 1 otherwise.
Tests: scripts/test_fetch_specs.py
"""

import hashlib
import html.parser
import pathlib
import sys
import typing
import urllib.error
import urllib.request

ROOT = pathlib.Path(__file__).resolve().parent.parent
MANIFEST = ROOT / "scripts" / "specs.manifest"


class Entry(typing.NamedTuple):
    sha: str
    name: str
    url: str


def main(argv, manifest=MANIFEST, default_out_dir=ROOT / "specs"):
    out_dir = pathlib.Path(argv[1]) if len(argv) > 1 else default_out_dir
    out_dir.mkdir(parents=True, exist_ok=True)
    failures = [entry for entry in read_manifest(manifest)
                if not fetch(entry, out_dir)]
    for entry in failures:
        print(f"fetch-specs: {entry.name}: no copy with the SHA-256 of the "
              f"manifest ({entry.url})", file=sys.stderr)
    return 0 if not failures else 1


def read_manifest(path):
    entries = []
    lines = path.read_text(encoding="utf-8").splitlines()
    for number, line in enumerate(lines, start=1):
        if line.strip() and not line.startswith("#"):
            fields = line.split()
            if len(fields) == 3:
                entries.append(Entry(*fields))
            else:
                raise ValueError(f"{path}: line {number}: expected "
                                 f"'<sha256> <file> <url>'")
    return entries


def fetch(entry, out_dir):
    """True when out_dir holds the file of entry, with its text copy."""
    path = out_dir / entry.name
    correct = ensure_file(entry, path)
    if correct:
        ensure_text_copy(path)
    return correct


def ensure_file(entry, path):
    """True when path holds the file of entry.  A wrong file is removed,
    with its text copy, and the file is downloaded again."""
    if is_correct(path, entry.sha):
        return True
    else:
        remove_with_text_copy(path)
        data = try_download(entry.url)
        if data is not None and sha256(data) == entry.sha:
            path.write_bytes(data)
            return True
        else:
            return False


def ensure_text_copy(path):
    """Writes the text copy of an HTML file when it is missing."""
    if path.suffix == ".html" and not text_path(path).exists():
        text = html_to_text(path.read_text(encoding="utf-8"))
        text_path(path).write_text(text, encoding="utf-8")


def is_correct(path, expected_sha):
    return path.exists() and sha256(path.read_bytes()) == expected_sha


def try_download(url):
    try:
        return download(url)
    except urllib.error.URLError as error:
        print(f"fetch-specs: {url}: {error}", file=sys.stderr)
        return None


def download(url):
    request = urllib.request.Request(url, headers={"User-Agent": "xb-fetch-specs"})
    with urllib.request.urlopen(request, timeout=60) as response:
        return response.read()


def sha256(data):
    return hashlib.sha256(data).hexdigest()


def text_path(path):
    return path.with_suffix(".txt")


def remove_with_text_copy(path):
    for stale in (path, text_path(path)):
        stale.unlink(missing_ok=True)


def html_to_text(markup):
    parser = TextExtractor()
    parser.feed(markup)
    parser.close()
    return parser.text()


class TextExtractor(html.parser.HTMLParser):
    """Keeps the text of a page, with a line break after each block."""

    BLOCKS = {"p", "div", "br", "li", "tr", "h1", "h2", "h3", "h4", "h5",
              "h6", "pre", "dt", "dd", "table", "blockquote"}
    HIDDEN = {"script", "style"}

    def __init__(self):
        super().__init__(convert_charrefs=True)
        self.parts = []
        self.hidden_depth = 0

    def handle_starttag(self, tag, attrs):
        if tag in self.HIDDEN:
            self.hidden_depth += 1
        elif tag in self.BLOCKS:
            self.parts.append("\n")

    def handle_endtag(self, tag):
        if tag in self.HIDDEN:
            # A stray end tag must not hide the text after it.
            self.hidden_depth = max(0, self.hidden_depth - 1)
        elif tag in self.BLOCKS:
            self.parts.append("\n")

    def handle_data(self, data):
        if self.hidden_depth == 0:
            self.parts.append(data)

    def text(self):
        return normalize_lines("".join(self.parts))


def normalize_lines(raw):
    """The lines of raw without trailing spaces, with no blank line at the
    start or the end, and with no two blank lines in a row."""
    kept = []
    for line in (line.rstrip() for line in raw.splitlines()):
        if line or (kept and kept[-1]):
            kept.append(line)
    while kept and not kept[-1]:
        kept.pop()
    return "\n".join(kept) + "\n"


if __name__ == "__main__":
    sys.exit(main(sys.argv))

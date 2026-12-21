"""Check the destination paths in repository Markdown links and images."""

import re
import subprocess
from pathlib import Path
from urllib.parse import unquote, urlsplit

# Recognize inline links and reference definitions used by the documentation.
LINK = re.compile(r"\]\(\s*(?:<([^>]+)>|([^\s)]+))|^ {0,3}\[[^\]]+\]:\s*(?:<([^>]+)>|(\S+))")
FENCE = re.compile(r"^ {0,3}(`{3,}|~{3,})")


def check_file(root, source):
    fence = None
    for line_number, line in enumerate(source.read_text(encoding="utf-8").splitlines(), 1):
        marker = FENCE.match(line)
        if marker:
            run = marker.group(1)
            if fence is None:
                fence = run
            elif run.startswith(fence) and not line[marker.end():].strip():
                fence = None
            continue
        if fence is not None:
            continue
        for match in LINK.finditer(line):
            target = next(value for value in match.groups() if value is not None)
            url = urlsplit(target)
            if url.scheme or url.netloc or not url.path:
                continue
            path = unquote(url.path)
            link = root / path.lstrip("/") if path.startswith("/") else source.parent / path
            resolved = link.resolve()
            if not resolved.is_relative_to(root) or not resolved.exists():
                yield f"{source.relative_to(root)}:{line_number}: missing local link {target}"


def main():
    root = Path(__file__).resolve().parents[1]
    files = subprocess.check_output(["git", "ls-files", "-z", "--", "*.md"], cwd=root)
    markdown = [root / name.decode() for name in files.split(b"\0") if name]
    failures = [error for source in markdown for error in check_file(root, source)]
    if failures:
        print("\n".join(failures))
        return 1
    print(f"Checked local link paths in {len(markdown)} Markdown files.")
    return 0


if __name__ == "__main__":
    raise SystemExit(main())

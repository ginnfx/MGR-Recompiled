#!/usr/bin/env python3
"""Turn a release-notes/<version>.md file into the small HTML page Sparkle
shows in its update window. Handles what the notes use: '# ' / '## ' headings,
'- ' bullets and plain lines. Usage: notes_to_html.py <notes.md> <out.html>"""
import html
import sys
from pathlib import Path

STYLE = "body{font:13px -apple-system,sans-serif;margin:8px}h1,h2{font-size:14px;margin:10px 0 4px}ul{padding-left:18px;margin:4px 0}"


def convert(lines):
    out, in_list = [], False
    for raw in lines:
        line = raw.rstrip()
        is_item = line.startswith("- ")
        if in_list and not is_item:
            out.append("</ul>")
            in_list = False
        if not line:
            continue
        if line.startswith("## "):
            out.append(f"<h2>{html.escape(line[3:])}</h2>")
        elif line.startswith("# "):
            out.append(f"<h1>{html.escape(line[2:])}</h1>")
        elif is_item:
            if not in_list:
                out.append("<ul>")
                in_list = True
            out.append(f"<li>{html.escape(line[2:])}</li>")
        else:
            out.append(f"<p>{html.escape(line)}</p>")
    if in_list:
        out.append("</ul>")
    return f"<!DOCTYPE html><html><head><meta charset=\"utf-8\"><style>{STYLE}</style></head><body>" + "".join(out) + "</body></html>\n"


def main():
    if len(sys.argv) != 3:
        sys.exit(__doc__)
    source = Path(sys.argv[1])
    if not source.is_file():
        sys.exit(f"notes_to_html: {source} not found")
    Path(sys.argv[2]).write_text(convert(source.read_text(encoding="utf-8").splitlines()), encoding="utf-8")


if __name__ == "__main__":
    main()

#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-2.0-only OR GPL-3.0-only
"""Build Pages import files from docs/*.nomen.

Pages imports Markdown, so each document becomes a small .md wrapper with
frontmatter and an @nomencode body. Pass the output directory to
`pages:import` on the site.
"""

import argparse
import json
import re
from pathlib import Path


def directive(text, name):
    match = re.search(r"^@%s[ \t]+(.+?)[ \t]*$" % name, text, re.M)
    return match.group(1) if match else ""


def rewrite_site_links(text, base):
    def replace(match):
        href = match.group(1)
        if href.startswith(("/", "#", "?", "http://", "https://", "mailto:")):
            return match.group(0)
        return '<a href="%s/%s">' % (base, href)

    return re.sub(r'<a href="([^"]+)">', replace, text)


def main():
    parser = argparse.ArgumentParser()
    parser.add_argument("docs", nargs="?", default="docs")
    parser.add_argument("out")
    parser.add_argument("--base", default="/w/nomencode")
    args = parser.parse_args()

    source = Path(args.docs)
    output = Path(args.out)
    order = json.loads((source / "_order.json").read_text(encoding="utf-8"))
    output.mkdir(parents=True, exist_ok=True)

    count = 0
    for path in sorted(source.glob("*.nomen")):
        text = path.read_text(encoding="utf-8")
        title = directive(text, "title") or path.stem
        summary = directive(text, "description")
        sort = int(order.get(path.stem, 0))
        front = (
            "---\n"
            "title: %s\n"
            "summary: %s\n"
            "sort: %d\n"
            "---\n"
            "@nomencode\n" % (title, summary, sort)
        )
        body = re.sub(r"\A(?:@(?:title|description)[ \t]+.*\n)+\n?", "", text)
        body = rewrite_site_links(body, args.base)
        (output / (path.stem + ".md")).write_text(front + body,
                                                  encoding="utf-8",
                                                  newline="\n")
        count += 1
    print("%d document(s) written to %s" % (count, output))


if __name__ == "__main__":
    main()

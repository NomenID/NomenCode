---
title: Modules
summary: Run external programs as parser extensions, with three trigger types and a JSON protocol.
sort: 60
---

Modules let NomenCode call an external command during parsing. The command can
be written in any language that is installed on the machine.

Modules do not run unless the config sets `"modules_enabled": true` or the
command line includes `--allow-modules`. `--safe` ignores the config file and
disables both modules and file templates.

## Configuration

```json
{
  "modules_enabled": true,
  "modules": {
    "upper": {
      "command": ["python", "modules/upper.py"],
      "language": "python",
      "output": "text"
    },
    "emoji": {
      "command": ["node", "modules/emoji.js"],
      "language": "js",
      "output": "html",
      "trigger": {
        "type": "pattern",
        "pattern": ":*:",
        "allow": "a-z0-9_+-"
      }
    },
    "notice": {
      "command": ["node", "modules/notice.js"],
      "output": "html",
      "trigger": {
        "type": "line",
        "prefix": "!! "
      }
    }
  }
}
```

The working directory is the directory containing the active config file.
Relative script paths work as written.

`command` may be an array or a string. The array form is preferred: it avoids
shell quoting. A string runs through `cmd.exe /c` on Windows and `/bin/sh -c`
elsewhere.

`timeout_ms` defaults to 5000 and is clamped to 100–600000.

## Triggers

| Type | Invocation |
|---|---|
| `function` (default) | `{{#upper|hello}}` or `{{#upper:hello}}` |
| `pattern` | Inline text matching a pattern with one `*`, such as `:smile:` |
| `line` | A line starting with `trigger.prefix`, such as `!! text` |

For function triggers, the first argument may follow the module name with `:`.
Remaining arguments are separated by `|`. `{{#upper:hello|again}}` passes two
arguments.

Pattern triggers match the text between the parts around `*`. The `*` part must
be 1–64 characters and must satisfy `allow`. If `allow` is omitted, any
non-whitespace bytes are accepted.

## Input

The command receives one JSON object on standard input:

```json
{
  "module": "emoji",
  "trigger": "pattern",
  "match": "smile",
  "text": ":smile:",
  "args": ["hello", "again"],
  "named": {"mode": "short"},
  "page": {
    "title": "Page title",
    "path": "/path/to/page.nomen"
  }
}
```

`match` is the wildcard part for pattern triggers, or empty for other triggers.
`text` is the full matched text for pattern and line triggers.
`args` contains all argument values in order; `named` contains the named ones.

## Output

The command writes its result to standard output. It may be plain text or a JSON
object:

```json
{"html": "<span class=\"emoji\">smile</span>"}
```

Accepted JSON keys are `html`, `text`, `nomen`, and `markdown`. If the output is
not JSON, the module's `output` setting decides how to read it:

| `output` | Meaning |
|---|---|
| `text` (default) | Escaped text |
| `html` | Raw HTML |
| `nomen` | Parsed as NomenCode |
| `markdown` | Converted to NomenCode, then parsed |

A non-zero exit status or a timeout becomes an error diagnostic.

## Example: uppercase

`modules/upper.py`:

```python
import json
import sys

request = json.load(sys.stdin)
value = ""
if request.get("args"):
    value = request["args"][0]
print(json.dumps({"text": value.upper()}))
```

Use it with `{{#upper|hello}}` or `{{#upper:hello}}`.

## Declarative replacements

For fixed text replacements, `symbols` avoids starting a process. It runs during
inline parsing, before modules and `{tag}` handling. The longest matching key
wins, and the replacement is plain text:

```json
{
  "symbols": {
    "-->": "→",
    "<->": "↔"
  }
}
```

Use a module when the replacement needs arguments, page context, or code.

#!/usr/bin/env python3
import json
import os
import socket
import subprocess
import sys
import tempfile
import time
import urllib.error
import urllib.request
from pathlib import Path

ROOT = Path(__file__).resolve().parents[1]
BIN = Path(os.environ.get("NC_BIN", ROOT / "build" / "nomencode.exe"))
if not BIN.exists():
    BIN = ROOT / "nomencode"

passed = 0
failed = 0


def run(args, stdin=None, cwd=ROOT, check=False):
    proc = subprocess.run(
        [str(BIN)] + args,
        input=stdin,
        cwd=str(cwd),
        stdout=subprocess.PIPE,
        stderr=subprocess.PIPE,
        text=True,
        encoding="utf-8",
        errors="replace",
    )
    if check and proc.returncode != 0:
        raise AssertionError(
            f"command failed: {args}\nstdout:\n{proc.stdout}\nstderr:\n{proc.stderr}"
        )
    return proc


def test(name, fn):
    global passed, failed
    try:
        fn()
        passed += 1
        print(f"PASS {name}")
    except Exception as exc:
        failed += 1
        print(f"FAIL {name}: {exc}")


def test_check_example():
    proc = run(["check", "examples/site"], check=True)
    assert "0 error(s)" in proc.stdout, proc.stdout
    assert "warning" not in proc.stderr, proc.stderr


def test_run_example():
    proc = run(["run", "examples/site/index.nomen"], check=True)
    assert ": OK" in proc.stdout, proc.stdout


def test_render_example():
    proc = run(["render", "examples/site/index.nomen", "--full"], check=True)
    html = proc.stdout
    for needle in [
        "<h2>Welcome</h2>",
        '<span class="emoji" data-name="smile">',
        "HELLO FROM PYTHON",
        "A → B and A ↔ B",
        '<aside class="notice">',
        '<span class="badge">New</span>',
        '<span class="badge">Click me</span>',
        '<span class="nc-redlink">',
        "<title>NomenCode example</title>",
    ]:
        assert needle in html, f"missing {needle!r}"


def test_ast():
    proc = run(["ast", "examples/site/about.nomen"], check=True)
    data = json.loads(proc.stdout)
    assert data["title"] == "About"
    assert data["blocks"][0]["type"] == "heading"
    assert data["blocks"][0]["level"] == 2


def test_markdown():
    proc = run(["md", "examples/site/index.nomen"], check=True)
    md = proc.stdout
    assert "## Welcome" in md
    assert "**bold**" in md
    assert "[About](/about.nomen)" in md
    assert "```php" in md


def test_from_markdown():
    src = "# Title\n\nSome **bold** and [link](/about).\n\n- one\n- two\n  - nested\n"
    proc = run(["from-md", "-"], stdin=src, check=True)
    out = proc.stdout
    assert ":: Title" in out
    assert "{b}bold{/b}" in out
    assert "{link:/about|link}" in out
    assert "::* one" in out


def test_from_html():
    src = '<h1>Title</h1><p>Hello <strong>world</strong> and <a href="/x">link</a>.</p><ul><li>One</li></ul>'
    proc = run(["from-html", "-"], stdin=src, check=True)
    out = proc.stdout
    assert ":: Title" in out
    assert "{b}world{/b} and" in out
    assert "{link:/x|link}" in out
    assert "::* One" in out


def test_syntax_error():
    with tempfile.TemporaryDirectory() as tmp:
        path = Path(tmp) / "bad.nomen"
        path.write_text("::code php\necho 1;\n", encoding="utf-8")
        proc = run(["check", str(path)])
        assert proc.returncode == 1
        assert "missing ::end" in proc.stderr


def test_strict_warning():
    with tempfile.TemporaryDirectory() as tmp:
        path = Path(tmp) / "warn.nomen"
        path.write_text("{b}unclosed tag\n", encoding="utf-8")
        normal = run(["check", str(path)])
        assert normal.returncode == 0, normal.stderr
        strict = run(["check", str(path), "--strict"])
        assert strict.returncode == 1
        assert "error:" in strict.stderr


def test_template_recursion():
    with tempfile.TemporaryDirectory() as tmp:
        site = Path(tmp)
        tpl = site / "templates"
        tpl.mkdir()
        (tpl / "Loop.nomen").write_text("{{Loop}}\n", encoding="utf-8")
        config = {
            "templates": {"paths": [str(tpl.resolve())], "extensions": [".nomen"]},
        }
        (site / "nomencode.config.json").write_text(json.dumps(config), encoding="utf-8")
        page = site / "index.nomen"
        page.write_text("{{Loop}}\n", encoding="utf-8")
        proc = run(["run", str(page)])
        assert proc.returncode == 1, proc.stdout
        assert "recursion limit" in proc.stderr


def free_port():
    with socket.socket(socket.AF_INET, socket.SOCK_STREAM) as s:
        s.bind(("127.0.0.1", 0))
        return s.getsockname()[1]


def fetch(url):
    try:
        with urllib.request.urlopen(url, timeout=5) as resp:
            return resp.status, resp.read().decode("utf-8", "replace")
    except urllib.error.HTTPError as exc:
        return exc.code, exc.read().decode("utf-8", "replace")


def test_module_colon_syntax():
    with tempfile.TemporaryDirectory() as tmp:
        page = Path(tmp) / "colon.nomen"
        page.write_text("{{#upper:first|second}}\n", encoding="utf-8")
        proc = run(
            ["render", str(page), "--config", "examples/site/nomencode.config.json"],
            check=True,
        )
        assert "FIRST" in proc.stdout, proc.stdout


def test_redirect_and_output_file():
    with tempfile.TemporaryDirectory() as tmp:
        page = Path(tmp) / "redirect.nomen"
        page.write_text("@redirect|target=/about.nomen\n", encoding="utf-8")
        out = Path(tmp) / "page.html"
        proc = run(["render", str(page), "--full", "-o", str(out)], check=True)
        assert proc.stdout == ""
        html = out.read_text(encoding="utf-8")
        assert 'http-equiv="refresh"' in html
        assert "url=/about.nomen" in html


def test_server():
    port = free_port()
    proc = subprocess.Popen(
        [str(BIN), "serve", "examples/site", "--port", str(port)],
        cwd=str(ROOT),
        stdout=subprocess.PIPE,
        stderr=subprocess.PIPE,
        text=True,
    )
    try:
        base = f"http://127.0.0.1:{port}"
        ready = False
        for _ in range(100):
            try:
                status, _ = fetch(base + "/")
                ready = True
                break
            except Exception:
                time.sleep(0.05)
        assert ready, "server did not start"
        status, body = fetch(base + "/")
        assert status == 200 and "<h2>Welcome</h2>" in body
        status, body = fetch(base + "/about.nomen")
        assert status == 200 and "<h2>About this example</h2>" in body
        status, body = fetch(base + "/style.css")
        assert status == 200 and "background" in body
        status, _ = fetch(base + "/nomencode.config.json")
        assert status == 404
        status, _ = fetch(base + "/missing")
        assert status == 404
        status, body = fetch(base + "/templates/")
        assert status == 200 and "Card.nomen" in body
    finally:
        proc.terminate()
        try:
            proc.wait(timeout=5)
        except subprocess.TimeoutExpired:
            proc.kill()


def test_init():
    with tempfile.TemporaryDirectory() as tmp:
        proc = run(["init", tmp], check=True)
        assert (Path(tmp) / "nomencode.config.json").exists()
        second = run(["init", tmp])
        assert second.returncode == 1
        assert "already exists" in second.stderr


def main():
    if not BIN.exists():
        print(f"binary not found: {BIN}")
        return 2
    tests = [
        ("check example site", test_check_example),
        ("run example page", test_run_example),
        ("render example page", test_render_example),
        ("ast json", test_ast),
        ("markdown output", test_markdown),
        ("markdown to NomenCode", test_from_markdown),
        ("html to NomenCode", test_from_html),
        ("syntax error", test_syntax_error),
        ("strict warnings", test_strict_warning),
        ("template recursion", test_template_recursion),
        ("module colon syntax", test_module_colon_syntax),
        ("redirect and output file", test_redirect_and_output_file),
        ("http server", test_server),
        ("init config", test_init),
    ]
    for name, fn in tests:
        test(name, fn)
    print(f"\n{passed} passed, {failed} failed")
    return 1 if failed else 0


if __name__ == "__main__":
    sys.exit(main())

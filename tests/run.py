#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-2.0-only OR GPL-3.0-only

import json
import http.client
import os
import shutil
import socket
import struct
import subprocess
import sys
import tempfile
import threading
import time
import urllib.error
import urllib.parse
import urllib.request
from pathlib import Path

ROOT = Path(__file__).resolve().parents[1]


def find_binary():
    configured = os.environ.get("NC_BIN")
    if configured:
        return Path(configured)
    if os.name == "nt":
        names = [
            ROOT / "build" / "nomencode.exe",
            ROOT / "build" / "Release" / "nomencode.exe",
            ROOT / "build" / "Debug" / "nomencode.exe",
            ROOT / "nomencode.exe",
        ]
    else:
        names = [
            ROOT / "build" / "nomencode",
            ROOT / "nomencode",
            ROOT / "build" / "Release" / "nomencode",
            ROOT / "build" / "Debug" / "nomencode",
        ]
    for path in names:
        if path.exists():
            return path
    return names[0]


BIN = find_binary()

passed = 0
failed = 0
skipped = 0


class Skip(Exception):
    pass


def require(*commands):
    missing = [name for name in commands if shutil.which(name) is None]
    if missing:
        raise Skip("missing " + ", ".join(missing))


def run(args, stdin=None, cwd=ROOT, check=False, env=None):
    proc = subprocess.run(
        [str(BIN)] + args,
        input=stdin,
        cwd=str(cwd),
        stdout=subprocess.PIPE,
        stderr=subprocess.PIPE,
        text=True,
        encoding="utf-8",
        errors="replace",
        env=env,
    )
    if check and proc.returncode != 0:
        raise AssertionError(
            f"command failed: {args}\nstdout:\n{proc.stdout}\nstderr:\n{proc.stderr}"
        )
    return proc


def test(name, fn):
    global passed, failed, skipped
    try:
        fn()
        passed += 1
        print(f"PASS {name}")
    except Skip as exc:
        skipped += 1
        print(f"SKIP {name}: {exc}")
    except Exception as exc:
        failed += 1
        print(f"FAIL {name}: {exc}")


def test_help():
    proc = run(["help", "render"], check=True)
    assert "Usage: nomencode render" in proc.stdout
    proc = run(["render", "--help"], check=True)
    assert "Usage: nomencode render" in proc.stdout
    proc = run(["help", "missing"])
    assert proc.returncode == 2


def test_check_example():
    proc = run(["check", "examples/site"], check=True)
    assert "0 error(s)" in proc.stdout, proc.stdout
    assert "warning" not in proc.stderr, proc.stderr


def test_docs():
    proc = run(["check", "docs", "--strict"], check=True)
    assert "0 error(s)" in proc.stdout, proc.stdout


def test_readme_sync():
    proc = run(["md", "README.nomen"], check=True)
    expected = (ROOT / "README.md").read_text(encoding="utf-8")
    assert proc.stdout == expected, (
        "README.md is out of date; run: nomencode md README.nomen > README.md"
    )


def test_pages_import():
    with tempfile.TemporaryDirectory() as tmp:
        subprocess.run(
            [sys.executable, "scripts/pages-import.py", "docs", tmp],
            cwd=str(ROOT), check=True,
        )
        text = (Path(tmp) / "install.md").read_text(encoding="utf-8")
        assert text.startswith("---\ntitle: Installation\n")
        assert "\n@nomencode\n:: Release binaries" in text
        assert "@title Installation" not in text
        assert '@nomencode\n' in text
        assert '<a href="/w/nomencode/server">' in text


def test_run_example():
    require("node", "python")
    proc = run(["run", "examples/site/index.nomen"], check=True)
    assert ": OK" in proc.stdout, proc.stdout


def test_render_example():
    require("node", "python")
    proc = run(["render", "examples/site/index.nomen", "--full"], check=True)
    html = proc.stdout
    for needle in [
        "<h2 id=\"welcome\">Welcome</h2>",
        '<span class="emoji" data-name="smile">',
        "HELLO FROM PYTHON",
        "A → B and A ↔ B",
        '<aside class="notice">',
        '<span class="badge">New</span>',
        '<span class="badge">Click me</span>',
        '<a href="Missing page?nc-redlink=1" class="nc-redlink">this red link</a>',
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
    require("node", "python")
    proc = run(["md", "examples/site/index.nomen"], check=True)
    md = proc.stdout
    assert "## Welcome" in md
    assert "**bold**" in md
    assert "[About](/about.nomen)" in md
    assert "```php" in md


def test_table():
    src = (
        "::table\n"
        "| Key | Value |\n"
        "| :--- | ---: |\n"
        "| a | {b}b{/b} |\n"
        "::end\n"
    )
    proc = run(["render", "-"], stdin=src, check=True)
    html = proc.stdout
    assert '<div class="nc-table">' in html
    assert 'text-align:left' in html
    assert 'text-align:right' in html
    assert '<strong>b</strong>' in html


def test_html_block():
    src = '::html\n<div onclick="x"><script>alert(1)</script>ok</div>\n::end\n'
    proc = run(["render", "-"], stdin=src, check=True)
    out = proc.stdout
    assert '<div class="nc-html">' in out
    assert "<div>ok</div>" in out
    assert "onclick" not in out
    assert "<script" not in out

    proc = run(["render", "--allow-html", "-"], stdin=src, check=True)
    assert "<script" in proc.stdout
    assert 'onclick="x"' in proc.stdout


def test_bare_html():
    block = (
        '<div class="box" onclick="x">\n'
        '<strong>hi</strong>\n'
        '<script>alert(1)</script>\n'
        '</div>\n'
        '\n'
        'after\n'
    )
    out = run(["render", "-"], stdin=block, check=True).stdout
    assert '<div class="nc-html"><div class="box">' in out
    assert "<strong>hi</strong>" in out
    assert "<p>after</p>" in out
    assert "onclick" not in out
    assert "<script" not in out
    assert "alert(1)" not in out

    inline = 'hello <span class="x">world</span> <script>alert(1)</script>\n'
    out = run(["render", "-"], stdin=inline, check=True).stdout
    assert '<span class="x">world</span>' in out
    assert "&lt;script&gt;alert(1)&lt;/script&gt;" in out

    unclosed = 'hello <span class="x">world\n'
    out = run(["render", "-"], stdin=unclosed, check=True).stdout
    assert '<span class="x">world</span>' in out

    details = "<details open><summary>More</summary><kbd>Ctrl</kbd></details>\n"
    out = run(["render", "-"], stdin=details, check=True).stdout
    assert "<details open><summary>More</summary><kbd>Ctrl</kbd></details>" in out

    pre = "<pre>\na\n\nb\n</pre>\n\nx\n"
    out = run(["render", "-"], stdin=pre, check=True).stdout
    assert "<pre>" in out
    assert "<p>x</p>" in out
    assert "</pre></div>" in out

    balanced = "<div>hello\n"
    out = run(["render", "-"], stdin=balanced, check=True).stdout
    assert "<div>hello" in out
    assert "</div>" in out

    comment = "<!-- note -->\n<div>x</div>\n"
    out = run(["render", "-"], stdin=comment, check=True).stdout
    assert "note" not in out
    assert "<div>x</div>" in out


def test_html_urls():
    src = (
        '<p><a href="javascript:alert(1)">a</a> '
        '<a href="&#106;avascript:alert(1)">b</a> '
        '<a href="//evil.test">c</a> '
        '<a href="https://ok.test">d</a> '
        '<img src="x" onerror="alert(1)" width="100"></p>\n'
    )
    out = run(["render", "-"], stdin=src, check=True).stdout
    assert "javascript" not in out
    assert "//evil" not in out
    assert "onerror" not in out
    assert 'href="https://ok.test" rel="noopener nofollow"' in out
    assert 'src="x"' in out
    assert 'loading="lazy"' in out


def test_from_markdown():
    src = "# Title\n\nSome **bold** and [link](/about).\n\n- one\n- two\n  - nested\n"
    proc = run(["from-md", "-"], stdin=src, check=True)
    out = proc.stdout
    assert ":: Title" in out
    assert "{b}bold{/b}" in out
    assert "{link:/about|link}" in out
    assert "::* one" in out

    table = "| Key | Value |\n| --- | ---: |\n| a | b |\n"
    proc = run(["from-md", "-"], stdin=table, check=True)
    out = proc.stdout
    assert "::table" in out
    assert "| Key | Value |" in out
    assert "::end" in out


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


def test_template_limits():
    with tempfile.TemporaryDirectory() as tmp:
        site = Path(tmp)
        tpl = site / "templates"
        tpl.mkdir()
        (tpl / "T.nomen").write_text("ok", encoding="utf-8")
        config = {
            "templates": {"paths": [str(tpl.resolve())], "extensions": [".nomen"]},
        }
        (site / "nomencode.config.json").write_text(json.dumps(config), encoding="utf-8")
        page = site / "index.nomen"
        page.write_text(" ".join("{{T}}" for _ in range(513)), encoding="utf-8")
        proc = run(["run", str(page)])
        assert proc.returncode == 1, proc.stdout
        assert "expansion limit" in proc.stderr, proc.stderr

        (tpl / "Big.nomen").write_text("x" * (1024 * 1024 + 1), encoding="utf-8")
        page.write_text("{{Big}}", encoding="utf-8")
        proc = run(["run", str(page)])
        assert proc.returncode == 1, proc.stdout
        assert "1 MiB" in proc.stderr, proc.stderr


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


def fetch_no_redirect(url):
    parsed = urllib.parse.urlsplit(url)
    conn = http.client.HTTPConnection(parsed.hostname, parsed.port, timeout=5)
    path = parsed.path or "/"
    if parsed.query:
        path += "?" + parsed.query
    conn.request("GET", path)
    resp = conn.getresponse()
    body = resp.read().decode("utf-8", "replace")
    status = resp.status
    headers = dict(resp.getheaders())
    conn.close()
    return status, body, headers


def wait_ready(url):
    for _ in range(100):
        try:
            fetch(url)
            return True
        except Exception:
            time.sleep(0.05)
    return False


def test_module_colon_syntax():
    require("python")
    with tempfile.TemporaryDirectory() as tmp:
        page = Path(tmp) / "colon.nomen"
        page.write_text("{{#upper:first|second}}\n", encoding="utf-8")
        proc = run(
            ["render", str(page), "--config", "examples/site/nomencode.config.json"],
            check=True,
        )
        assert "FIRST" in proc.stdout, proc.stdout


def test_module_gate():
    with tempfile.TemporaryDirectory() as tmp:
        root = Path(tmp)
        config = root / "nomencode.config.json"
        config.write_text(
            json.dumps(
                {
                    "modules": {
                        "hi": {"command": [sys.executable, "-c", "print('ok')"], "trigger": "function"}
                    }
                }
            ),
            encoding="utf-8",
        )
        page = root / "page.nomen"
        page.write_text("{{#hi}}\n", encoding="utf-8")

        proc = run(["render", str(page), "--config", str(config)])
        assert proc.returncode == 1, proc.stdout
        assert "disabled" in proc.stderr, proc.stderr

        proc = run(["render", str(page), "--config", str(config), "--allow-modules"], check=True)
        assert "ok" in proc.stdout, proc.stdout


def test_safe_link_map():
    with tempfile.TemporaryDirectory() as tmp:
        links = Path(tmp) / "links.json"
        links.write_text(
            json.dumps({"install": "/w/install", "missing": None}),
            encoding="utf-8",
        )
        proc = run(
            ["render", "-", "--safe", "--links", str(links)],
            stdin="{link:install|安装} {link:missing|坏链}\n",
            check=True,
        )
        assert '<a href="/w/install" class="nc-internal">安装</a>' in proc.stdout, proc.stdout
        assert '<a href="missing?nc-redlink=1" class="nc-redlink">坏链</a>' in proc.stdout, proc.stdout


def test_offnomen():
    proc = run(
        ["render", "-", "--safe"],
        stdin="A <offnomen>{b}x{/b}</offnomen> B\n",
        check=True,
    )
    assert "{b}x{/b}" in proc.stdout, proc.stdout
    assert "<strong>" not in proc.stdout, proc.stdout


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


def test_redirect_codes():
    proc = run(["run", "-", "--safe"], stdin="@redirect|target=/about\n", check=True)
    assert "redirect -> /about (301)" in proc.stdout, proc.stdout
    proc = run(["run", "-", "--safe", "--redirect-status", "301"],
               stdin="@redirect|target=/about\n", check=True)
    assert "redirect -> /about (301)" in proc.stdout, proc.stdout
    proc = run(["run", "-", "--safe", "--redirect-status", "301"],
               stdin="@redirect|target=/about|code=302\n", check=True)
    assert "redirect -> /about (302)" in proc.stdout, proc.stdout
    proc = run(["run", "-", "--safe"], stdin="@redirect|target=/about|permanent\n", check=True)
    assert "redirect -> /about (301)" in proc.stdout, proc.stdout
    proc = run(["run", "-", "--safe"], stdin="@redirect|target=/about|301\n", check=True)
    assert "redirect -> /about (301)" in proc.stdout, proc.stdout


def test_redirect_placement_and_body():
    with tempfile.TemporaryDirectory() as tmp:
        page = Path(tmp) / "late.nomen"
        page.write_text(
            ":: First\n\n"
            "Content before the directive.\n\n"
            "@redirect|target=/next.nomen|code=301\n\n"
            ":: Second\n\n"
            "Content after the directive.\n",
            encoding="utf-8",
        )
        run(["check", str(page), "--strict"], check=True)

        data = json.loads(run(["ast", str(page)], check=True).stdout)
        assert data["redirect"] == "/next.nomen"
        assert data["redirect_status"] == 301

        full = run(["render", str(page), "--full"], check=True).stdout
        assert '<meta http-equiv="refresh" content="0; url=/next.nomen">' in full
        assert "Content before the directive." in full
        assert "Content after the directive." in full

        fragment = run(["render", str(page)], check=True).stdout
        assert "http-equiv" not in fragment
        assert "Content before the directive." in fragment
        assert "Content after the directive." in fragment


def test_render_meta():
    with tempfile.TemporaryDirectory() as tmp:
        page = Path(tmp) / "meta.nomen"
        page.write_text("@title|Meta page\n@description|A description\n\n:: Body\n",
                        encoding="utf-8")
        proc = run(["render", str(page), "--full"], check=True)
        out = proc.stdout
        assert '<meta name="generator" content="NomenCode' in out
        assert '<meta name="nomencode_version"' in out
        assert '<meta name="nomencode_edition" content="C">' in out
        assert '<meta name="nomencode_language"' in out
        assert '<meta name="description" content="A description">' in out
        assert '<meta property="og:title" content="Meta page">' in out
        assert '<meta property="og:description" content="A description">' in out
        assert '<meta name="nomencode_document" content="meta.nomen">' in out


def user_config_path(home):
    if os.name == "nt":
        return home / ".nomen" / "nomencode" / "config.json"
    if sys.platform == "darwin":
        return home / "Library" / "Application Support" / "nomen" / "nomencode" / "config.json"
    return home / ".config" / "nomen" / "nomencode" / "config.json"


def test_user_global_config():
    with tempfile.TemporaryDirectory() as tmp:
        root = Path(tmp)
        home = root / "home"
        site = root / "site"
        home.mkdir()
        site.mkdir()
        config_path = user_config_path(home)
        config_path.parent.mkdir(parents=True)
        templates = config_path.parent / "templates"
        templates.mkdir()
        (templates / "Global.nomen").write_text(":: From the user config\n", encoding="utf-8")
        config_path.write_text(
            json.dumps(
                {
                    "site": {"title": "Global title"},
                    "templates": {"paths": ["templates"], "extensions": [".nomen"]},
                }
            ),
            encoding="utf-8",
        )
        page = site / "index.nomen"
        page.write_text("{{Global}}\n", encoding="utf-8")

        env = os.environ.copy()
        env["HOME"] = str(home)
        env["USERPROFILE"] = str(home)
        env["XDG_CONFIG_HOME"] = ""
        proc = run(["render", str(page), "--full"], env=env, check=True)
        assert "<h2 id=\"from-the-user-config\">From the user config</h2>" in proc.stdout, proc.stdout
        assert "<title>Global title</title>" in proc.stdout

        info = run(["config", str(site)], env=env, check=True)
        assert str(config_path).replace("\\", "/")[-40:] in info.stdout.replace("\\", "/")
        assert "(user-global)" in info.stdout

        local = site / "nomencode.config.json"
        local.write_text(
            json.dumps(
                {
                    "site": {"title": "Local title"},
                    "templates": {"paths": [str(templates)], "extensions": [".nomen"]},
                }
            ),
            encoding="utf-8",
        )
        proc = run(["render", str(page), "--full"], env=env, check=True)
        assert "<title>Local title</title>" in proc.stdout


def test_server():
    require("node", "python")
    with tempfile.TemporaryDirectory() as tmp:
        port = free_port()
        env = os.environ.copy()
        env["NOMENCODE_STATE_DIR"] = str(Path(tmp) / "state")
        proc = subprocess.Popen(
            [str(BIN), "serve", "examples/site", "--port", str(port)],
            cwd=str(ROOT),
            stdout=subprocess.PIPE,
            stderr=subprocess.PIPE,
            text=True,
            env=env,
        )
        try:
            base = f"http://127.0.0.1:{port}"
            assert wait_ready(base + "/"), "server did not start"
            status, body = fetch(base + "/")
            assert status == 200 and "<h2 id=\"welcome\">Welcome</h2>" in body
            assert "data:image/svg+xml;base64" in body
            assert f'<meta property="og:url" content="{base}/">' in body
            status, body = fetch(base + "/about.nomen")
            assert status == 200 and "<h2 id=\"about-this-example\">About this example</h2>" in body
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


def rpc_call(port, op, body=b"", links=None):
    header = {"op": op}
    if links:
        header["links"] = links
    payload = json.dumps(header).encode("utf-8")
    frame = struct.pack(">II", 0x4E433031, len(payload)) + payload
    frame += struct.pack(">I", len(body)) + body
    with socket.create_connection(("127.0.0.1", port), timeout=5) as sock:
        sock.sendall(frame)
        head = b""
        while len(head) < 12:
            chunk = sock.recv(12 - len(head))
            if not chunk:
                raise AssertionError("daemon closed the connection")
            head += chunk
        magic, status, length = struct.unpack(">III", head)
        data = b""
        while len(data) < length:
            chunk = sock.recv(length - len(data))
            if not chunk:
                raise AssertionError("daemon closed the body")
            data += chunk
    assert magic == 0x4E433031, hex(magic)
    return status, data.decode("utf-8", "replace")


def wait_port(port):
    for _ in range(100):
        try:
            with socket.create_connection(("127.0.0.1", port), timeout=0.2):
                return True
        except OSError:
            time.sleep(0.05)
    return False


def test_daemon():
    port = free_port()
    proc = subprocess.Popen(
        [str(BIN), "daemon", "examples/site", "--port", str(port), "--safe", "--quiet"],
        cwd=str(ROOT), stdout=subprocess.PIPE, stderr=subprocess.PIPE, text=True)
    try:
        assert wait_port(port), "daemon did not start"
        status, body = rpc_call(port, "ping")
        assert status == 0 and body == "pong"
        status, body = rpc_call(port, "version")
        assert status == 0 and body and body[0].isdigit()
        status, body = rpc_call(port, "render", ":: Hello\n\nworld".encode())
        assert status == 0 and '<h2 id="hello">Hello</h2>' in body
        status, body = rpc_call(port, "render", b"{link: foo}", {"foo": "/bar"})
        assert status == 0 and 'href="/bar"' in body
        status, _ = rpc_call(port, "nope")
        assert status == 2

        failures = []

        def one():
            try:
                st, html = rpc_call(port, "render", b":: Hi")
                if st != 0 or "Hi" not in html:
                    failures.append((st, html))
            except Exception as exc:  # noqa: BLE001 - reported through failures
                failures.append(exc)

        threads = [threading.Thread(target=one) for _ in range(8)]
        for t in threads:
            t.start()
        for t in threads:
            t.join()
        assert not failures, failures
    finally:
        proc.terminate()
        try:
            proc.wait(timeout=5)
        except subprocess.TimeoutExpired:
            proc.kill()


def test_serve_workers():
    with tempfile.TemporaryDirectory() as tmp:
        site = Path(tmp)
        (site / "index.nomen").write_text(":: Hi\n", encoding="utf-8")
        port = free_port()
        env = os.environ.copy()
        env["NOMENCODE_STATE_DIR"] = str(site / "state")
        proc = subprocess.Popen(
            [str(BIN), "serve", str(site), "--port", str(port), "--workers", "4"],
            stdout=subprocess.PIPE, stderr=subprocess.PIPE, text=True, env=env)
        try:
            base = f"http://127.0.0.1:{port}"
            assert wait_ready(base + "/"), "server did not start"
            stalled = socket.create_connection(("127.0.0.1", port), timeout=5)
            try:
                stalled.sendall(b"GET / HTTP/1.1\r\nHost: x\r\n")
                time.sleep(0.3)
                status, body = fetch(base + "/")
                assert status == 200 and "Hi" in body
            finally:
                stalled.close()
        finally:
            proc.terminate()
            try:
                proc.wait(timeout=8)
            except subprocess.TimeoutExpired:
                proc.kill()


def test_static_policy():
    with tempfile.TemporaryDirectory() as tmp:
        root = Path(tmp)
        site = root / "site"
        site.mkdir()
        (site / "nomencode.config.json").write_text(json.dumps({
            "site": {"title": "Static test"},
            "serve": {
                "static": "deny",
                "denied_status": 403,
                "denied_body": "Nope\n",
                "redirect_status": 301,
            },
        }), encoding="utf-8")
        (site / "index.nomen").write_text(":: Home\n", encoding="utf-8")
        (site / "style.css").write_text("body{}\n", encoding="utf-8")
        (site / "r.nomen").write_text("@redirect|target=/index.nomen\n", encoding="utf-8")
        (site / "r302.nomen").write_text("@redirect|target=/index.nomen|code=302\n",
                                        encoding="utf-8")
        port = free_port()
        env = os.environ.copy()
        env["NOMENCODE_STATE_DIR"] = str(root / "state")
        proc = subprocess.Popen([str(BIN), "serve", str(site), "--port", str(port)],
                                stdout=subprocess.PIPE, stderr=subprocess.PIPE,
                                text=True, env=env)
        try:
            base = f"http://127.0.0.1:{port}"
            assert wait_ready(base + "/"), "server did not start"
            status, body = fetch(base + "/")
            assert status == 200 and "Home" in body
            status, body = fetch(base + "/style.css")
            assert status == 403 and body == "Nope\n"
            status, _ = fetch(base + "/missing")
            assert status == 404
            status, body, headers = fetch_no_redirect(base + "/r.nomen")
            assert status == 301 and headers.get("Location") == "/index.nomen"
            assert body == ""
            status, _, headers = fetch_no_redirect(base + "/r302.nomen")
            assert status == 302 and headers.get("Location") == "/index.nomen"
        finally:
            proc.terminate()
            try:
                proc.wait(timeout=5)
            except subprocess.TimeoutExpired:
                proc.kill()


def test_static_cli_override():
    with tempfile.TemporaryDirectory() as tmp:
        root = Path(tmp)
        site = root / "site"
        site.mkdir()
        (site / "index.nomen").write_text(":: Home\n", encoding="utf-8")
        (site / "style.css").write_text("body{}\n", encoding="utf-8")
        (site / "image.png").write_text("png\n", encoding="utf-8")
        port = free_port()
        env = os.environ.copy()
        env["NOMENCODE_STATE_DIR"] = str(root / "state")
        proc = subprocess.Popen(
            [str(BIN), "serve", str(site), "--port", str(port), "--static-ext", ".css"],
            stdout=subprocess.PIPE, stderr=subprocess.PIPE, text=True, env=env)
        try:
            base = f"http://127.0.0.1:{port}"
            assert wait_ready(base + "/"), "server did not start"
            status, body = fetch(base + "/style.css")
            assert status == 200 and "body" in body
            status, _ = fetch(base + "/image.png")
            assert status == 404
            status, _ = fetch(base + "/index.nomen")
            assert status == 200
        finally:
            proc.terminate()
            try:
                proc.wait(timeout=5)
            except subprocess.TimeoutExpired:
                proc.kill()


def wait_for_state(state_dir):
    for _ in range(100):
        files = sorted(state_dir.glob("server-*.json"))
        if files:
            try:
                return files[0], json.loads(files[0].read_text(encoding="utf-8"))
            except (OSError, ValueError):
                pass
        time.sleep(0.05)
    return None, None


def start_open(page, state_dir, port, extra=None):
    env = os.environ.copy()
    env["NOMENCODE_STATE_DIR"] = str(state_dir)
    args = [str(BIN), "open", str(page), "--port", str(port), "--no-browser"]
    if extra:
        args.extend(extra)
    return subprocess.Popen(
        args,
        cwd=str(page.parent),
        stdout=subprocess.PIPE,
        stderr=subprocess.PIPE,
        text=True,
        env=env,
    )


def stop_open(proc):
    proc.terminate()
    try:
        proc.wait(timeout=5)
    except subprocess.TimeoutExpired:
        proc.kill()


def test_open_help():
    proc = run(["help", "open"], check=True)
    assert "Usage: nomencode open" in proc.stdout
    proc = run(["open", "--help"], check=True)
    assert "Usage: nomencode open" in proc.stdout


def test_open_page():
    with tempfile.TemporaryDirectory() as tmp:
        site = Path(tmp) / "site"
        site.mkdir()
        page = site / "page.nomen"
        page.write_text(":: Opened page\n", encoding="utf-8")
        state = Path(tmp) / "state"
        port = free_port()
        proc = start_open(page, state, port)
        try:
            state_file, info = wait_for_state(state)
            assert state_file, "state file was not written"
            actual = info["port"]
            status, body = fetch(f"http://127.0.0.1:{actual}/page.nomen")
            assert status == 200 and "<h2 id=\"opened-page\">Opened page</h2>" in body
        finally:
            stop_open(proc)


def test_open_busy_port():
    with tempfile.TemporaryDirectory() as tmp:
        site = Path(tmp) / "site"
        site.mkdir()
        page = site / "page.nomen"
        page.write_text(":: Fallback page\n", encoding="utf-8")
        state = Path(tmp) / "state"
        with socket.socket(socket.AF_INET, socket.SOCK_STREAM) as busy:
            busy.bind(("127.0.0.1", 0))
            busy.listen(1)
            port = busy.getsockname()[1]

            plain = subprocess.run(
                [str(BIN), "open", str(page), "--port", str(port), "--no-browser"],
                cwd=str(site), stdout=subprocess.PIPE, stderr=subprocess.PIPE,
                text=True, env=dict(os.environ, NOMENCODE_STATE_DIR=str(state)),
            )
            assert plain.returncode == 3, plain.stderr
            assert "--another" in plain.stderr
            assert "--port" in plain.stderr

            proc = start_open(page, state, port, extra=["--another"])
            try:
                state_file, info = wait_for_state(state)
                assert state_file, "state file was not written"
                actual = info["port"]
                assert actual != port, "open used the busy port"
                status, body = fetch(f"http://127.0.0.1:{actual}/page.nomen")
                assert status == 200 and "<h2 id=\"fallback-page\">Fallback page</h2>" in body
            finally:
                stop_open(proc)


def test_open_reuse_and_conflict():
    with tempfile.TemporaryDirectory() as tmp:
        root = Path(tmp)
        first = root / "first"
        second = root / "second"
        first.mkdir()
        second.mkdir()
        (first / "page.nomen").write_text(":: First\n", encoding="utf-8")
        (first / "other.nomen").write_text(":: Other\n", encoding="utf-8")
        nested = first / "nested"
        nested.mkdir()
        (nested / "deep.nomen").write_text(":: Deep\n", encoding="utf-8")
        similar = root / "first-other"
        similar.mkdir()
        (similar / "page.nomen").write_text(":: Similar\n", encoding="utf-8")
        (second / "page.nomen").write_text(":: Second\n", encoding="utf-8")
        state = root / "state"
        env = dict(os.environ, NOMENCODE_STATE_DIR=str(state))
        port = free_port()
        proc = start_open(first / "page.nomen", state, port)
        try:
            _, info = wait_for_state(state)
            assert info, "state file was not written"

            reused = subprocess.run(
                [str(BIN), "open", str(first / "other.nomen"), "--port", str(port),
                 "--no-browser"],
                cwd=str(first), stdout=subprocess.PIPE, stderr=subprocess.PIPE,
                text=True, env=env, timeout=10,
            )
            assert reused.returncode == 0, reused.stderr
            assert "Using the server already running" in reused.stdout
            assert len(list(state.glob("server-*.json"))) == 1

            nested_open = subprocess.run(
                [str(BIN), "open", str(nested / "deep.nomen"), "--port", str(port),
                 "--no-browser", "--desktop"],
                cwd=str(first), stdout=subprocess.PIPE, stderr=subprocess.PIPE,
                text=True, env=env, timeout=10,
            )
            assert nested_open.returncode == 0, nested_open.stderr
            assert "Using the server already running" in nested_open.stdout
            assert f"Page: http://127.0.0.1:{port}/nested/deep.nomen" in nested_open.stdout
            assert len(list(state.glob("server-*.json"))) == 1

            similar_open = subprocess.run(
                [str(BIN), "open", str(similar / "page.nomen"), "--port", str(port),
                 "--no-browser"],
                cwd=str(similar), stdout=subprocess.PIPE, stderr=subprocess.PIPE,
                text=True, env=env, timeout=10,
            )
            assert similar_open.returncode == 3, similar_open.stdout

            conflict = subprocess.run(
                [str(BIN), "open", str(second / "page.nomen"), "--port", str(port),
                 "--no-browser"],
                cwd=str(second), stdout=subprocess.PIPE, stderr=subprocess.PIPE,
                text=True, env=env, timeout=10,
            )
            assert conflict.returncode == 3, conflict.stderr
            assert "--another" in conflict.stderr and "--restart" in conflict.stderr

            other = start_open(second / "page.nomen", state, port, extra=["--another"])
            try:
                for _ in range(100):
                    if len(list(state.glob("server-*.json"))) >= 2:
                        break
                    time.sleep(0.05)
                ports = [json.loads(p.read_text())["port"]
                         for p in state.glob("server-*.json")]
                assert len(ports) == 2 and len(set(ports)) == 2, ports
            finally:
                stop_open(other)
        finally:
            stop_open(proc)


def test_open_restart():
    with tempfile.TemporaryDirectory() as tmp:
        root = Path(tmp)
        first = root / "first"
        second = root / "second"
        first.mkdir()
        second.mkdir()
        (first / "page.nomen").write_text(":: First\n", encoding="utf-8")
        (second / "page.nomen").write_text(":: Second\n", encoding="utf-8")
        state = root / "state"
        env = dict(os.environ, NOMENCODE_STATE_DIR=str(state))
        port = free_port()
        proc = start_open(first / "page.nomen", state, port)
        replaced = None
        try:
            _, info = wait_for_state(state)
            assert info, "state file was not written"
            old_pid = info["pid"]

            replaced = start_open(second / "page.nomen", state, port, extra=["--restart"])
            new_info = None
            for _ in range(120):
                files = list(state.glob("server-*.json"))
                if files:
                    candidate = json.loads(files[0].read_text())
                    if candidate["pid"] != old_pid:
                        new_info = candidate
                        break
                time.sleep(0.05)
            assert new_info, "the server was not replaced"
            assert new_info["port"] == port
            proc.wait(timeout=5)
            status, body = fetch(f"http://127.0.0.1:{port}/page.nomen")
            assert status == 200 and "<h2 id=\"second\">Second</h2>" in body
        finally:
            if replaced and replaced.poll() is None:
                stop_open(replaced)
            if proc.poll() is None:
                stop_open(proc)


def test_status():
    with tempfile.TemporaryDirectory() as tmp:
        site = Path(tmp) / "site"
        site.mkdir()
        (site / "page.nomen").write_text(":: Status\n", encoding="utf-8")
        state = Path(tmp) / "state"
        env = dict(os.environ, NOMENCODE_STATE_DIR=str(state))
        port = free_port()
        proc = start_open(site / "page.nomen", state, port)
        try:
            _, info = wait_for_state(state)
            assert info, "state file was not written"
            status = run(["status"], env=env, check=True)
            assert f"pid {info['pid']}" in status.stdout
            assert f":{info['port']}/" in status.stdout
            assert str(site).replace("\\", "/") in status.stdout.replace("\\", "/")
        finally:
            stop_open(proc)


def test_open_stop():
    with tempfile.TemporaryDirectory() as tmp:
        site = Path(tmp) / "site"
        site.mkdir()
        page = site / "page.nomen"
        page.write_text(":: Stop page\n", encoding="utf-8")
        state = Path(tmp) / "state"
        env = os.environ.copy()
        env["NOMENCODE_STATE_DIR"] = str(state)
        port = free_port()
        proc = start_open(page, state, port)
        try:
            state_file, info = wait_for_state(state)
            assert state_file, "state file was not written"
            actual = info["port"]
            status, _ = fetch(f"http://127.0.0.1:{actual}/page.nomen")
            assert status == 200
            stopped = run(["stop"], env=env, check=True)
            assert f"stopped server {info['pid']}" in stopped.stdout
            proc.wait(timeout=5)
            answered = True
            try:
                fetch(f"http://127.0.0.1:{actual}/page.nomen")
            except Exception:
                answered = False
            assert not answered, "server is still answering after stop"
        finally:
            if proc.poll() is None:
                stop_open(proc)


def test_init():
    with tempfile.TemporaryDirectory() as tmp:
        proc = run(["init", tmp], check=True)
        config_path = Path(tmp) / "nomencode.config.json"
        assert config_path.exists()
        assert json.loads(config_path.read_text(encoding="utf-8"))["serve"]["port"] == 32919
        second = run(["init", tmp])
        assert second.returncode == 1
        assert "already exists" in second.stderr


def main():
    if not BIN.exists():
        print(f"binary not found: {BIN}")
        return 2
    tests = [
        ("help", test_help),
        ("check example site", test_check_example),
        ("docs", test_docs),
        ("readme sync", test_readme_sync),
        ("pages import", test_pages_import),
        ("run example page", test_run_example),
        ("render example page", test_render_example),
        ("table", test_table),
        ("html block", test_html_block),
        ("bare html", test_bare_html),
        ("html urls", test_html_urls),
        ("ast json", test_ast),
        ("markdown output", test_markdown),
        ("markdown to NomenCode", test_from_markdown),
        ("html to NomenCode", test_from_html),
        ("syntax error", test_syntax_error),
        ("strict warnings", test_strict_warning),
        ("template recursion", test_template_recursion),
        ("template limits", test_template_limits),
        ("module gate", test_module_gate),
        ("safe link map", test_safe_link_map),
        ("offnomen", test_offnomen),
        ("module colon syntax", test_module_colon_syntax),
        ("redirect and output file", test_redirect_and_output_file),
        ("redirect codes", test_redirect_codes),
        ("redirect placement and body", test_redirect_placement_and_body),
        ("render meta", test_render_meta),
        ("user global config", test_user_global_config),
        ("http server", test_server),
        ("serve workers", test_serve_workers),
        ("render daemon", test_daemon),
        ("static policy", test_static_policy),
        ("static cli override", test_static_cli_override),
        ("open help", test_open_help),
        ("open page", test_open_page),
        ("open busy port", test_open_busy_port),
        ("open reuse and conflict", test_open_reuse_and_conflict),
        ("open restart", test_open_restart),
        ("open stop", test_open_stop),
        ("status", test_status),
        ("init config", test_init),
    ]
    for name, fn in tests:
        test(name, fn)
    print(f"\n{passed} passed, {skipped} skipped, {failed} failed")
    return 1 if failed else 0


if __name__ == "__main__":
    sys.exit(main())

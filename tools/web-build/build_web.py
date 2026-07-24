#!/usr/bin/env python3
"""Build and verify embedded-web and static-demo frontend outputs."""

from __future__ import annotations

import argparse
import gzip
import re
import shutil
import sys
from pathlib import Path


ROOT = Path(__file__).resolve().parents[2]
SOURCE_DATA = ROOT / "data"
BUILD_ROOT = ROOT / "build"
WEB_OUTPUT = BUILD_ROOT / "web"
DEMO_OUTPUT = BUILD_ROOT / "demo"
PREVIEW_DIRECTORY = Path("assets/js/preview")
CSS_DIRECTORY = Path("assets/css")
CSS_SOURCE_FILES = (
    CSS_DIRECTORY / "tokens.css",
    CSS_DIRECTORY / "app.css",
    CSS_DIRECTORY / "responsive.css",
    PREVIEW_DIRECTORY / "styles.css",
)
PREVIEW_SCRIPTS = (
    "assets/js/preview/config.js",
    "assets/js/preview/mockApi.js",
)
MOCK_CONFIG, MOCK_ADAPTER = PREVIEW_SCRIPTS
MINIFY_SUFFIXES = {".html", ".css", ".js"}
PREVIEW_BLOCK = re.compile(
    r"\s*<!--\s*PREVIEW START:.*?-->.*?<!--\s*PREVIEW END\s*-->",
    flags=re.DOTALL,
)
class WebBuildError(RuntimeError):
    """The frontend source or processed web output is invalid."""


def main() -> int:
    parser = argparse.ArgumentParser(
        description="Build or verify frontend output under build/web or build/demo."
    )
    subparsers = parser.add_subparsers(dest="command", required=True)
    for command, help_text in (
        ("build", "Build the selected frontend output."),
        ("verify", "Verify the selected frontend output."),
        ("clean", "Remove the selected frontend output."),
    ):
        command_parser = subparsers.add_parser(command, help=help_text)
        command_parser.add_argument(
            "--target",
            choices=("web", "demo"),
            default="web",
            help="Frontend output target (default: web).",
        )
    args = parser.parse_args()

    try:
        if args.command == "build":
            build_web() if args.target == "web" else build_demo()
        elif args.command == "verify":
            verify_web() if args.target == "web" else verify_demo()
        else:
            clean_web() if args.target == "web" else clean_demo()
    except (WebBuildError, OSError) as error:
        print(f"web-build: {error}", file=sys.stderr)
        return 1
    return 0


def build_web() -> None:
    if not SOURCE_DATA.is_dir():
        raise WebBuildError(f"source frontend is missing: {display_path(SOURCE_DATA)}")
    verify_source_architecture()
    clean_web()
    WEB_OUTPUT.mkdir(parents=True)

    copied_files = 0
    for source in sorted(SOURCE_DATA.rglob("*")):
        relative = source.relative_to(SOURCE_DATA)
        if relative == PREVIEW_DIRECTORY or PREVIEW_DIRECTORY in relative.parents:
            continue
        target = WEB_OUTPUT / relative
        if source.is_dir():
            target.mkdir(parents=True, exist_ok=True)
        elif source.is_file():
            target.parent.mkdir(parents=True, exist_ok=True)
            shutil.copy2(source, target)
            copied_files += 1

    index_path = WEB_OUTPUT / "index.html"
    if not index_path.is_file():
        raise WebBuildError("processed frontend is missing index.html")
    index = index_path.read_text(encoding="utf-8")
    index, replacements = PREVIEW_BLOCK.subn("", index)
    if replacements != 1:
        raise WebBuildError(
            "expected exactly one preview block in frontend HTML"
        )
    write_utf8(index_path, index)
    minified_files = minify_files(WEB_OUTPUT)
    minified_size = sum(
        path.stat().st_size for path in WEB_OUTPUT.rglob("*") if path.is_file()
    )

    gzipped_files = gzip_output_files(WEB_OUTPUT)
    verify_web()
    payload_size = sum(
        path.stat().st_size for path in WEB_OUTPUT.rglob("*") if path.is_file()
    )
    print(f"Web output: {display_path(WEB_OUTPUT)}")
    print(f"Copied files: {copied_files}")
    print(f"Minified files: {minified_files}")
    print(f"Minified payload: {minified_size} bytes")
    print(f"Gzip files: {gzipped_files}")
    print(f"Gzip payload: {payload_size} bytes")


def clean_web() -> None:
    if WEB_OUTPUT.exists():
        shutil.rmtree(WEB_OUTPUT)


def verify_web() -> None:
    index_path = WEB_OUTPUT / "index.html.gz"
    if not index_path.is_file():
        raise WebBuildError(
            "build/web/index.html.gz is missing; run make build COMPONENT=web"
        )
    if (WEB_OUTPUT / PREVIEW_DIRECTORY).exists():
        raise WebBuildError("temporary preview directory leaked into build/web")
    output_files = sorted(path for path in WEB_OUTPUT.rglob("*") if path.is_file())
    for path in output_files:
        if path.suffix.lower() != ".gz":
            raise WebBuildError(
                f"release web file is not gzip-only: {display_path(path)}"
            )
        try:
            gzip.decompress(path.read_bytes())
        except (EOFError, OSError) as error:
            raise WebBuildError(f"invalid gzip file: {display_path(path)}") from error

    index = gzip.decompress(index_path.read_bytes()).decode("utf-8")
    if any(script in index for script in PREVIEW_SCRIPTS) or "PREVIEW START" in index:
        raise WebBuildError("temporary preview entry leaked into build/web/index.html")

    for attribute, value in re.findall(
        r"\b(src|href)=[\"']([^\"']+)[\"']", index, flags=re.IGNORECASE
    ):
        del attribute
        if value.startswith(("#", "http://", "https://", "data:")):
            continue
        logical_path = value.split("?", 1)[0].split("#", 1)[0]
        asset = WEB_OUTPUT / f"{logical_path}.gz"
        if not asset.is_file():
            raise WebBuildError(f"referenced web asset is missing: {value}")

    print(f"Verified web files: {len(output_files)}")


def build_demo() -> None:
    if not SOURCE_DATA.is_dir():
        raise WebBuildError(f"frontend source is missing: {display_path(SOURCE_DATA)}")
    verify_source_architecture()
    clean_demo()
    shutil.copytree(SOURCE_DATA, DEMO_OUTPUT, copy_function=shutil.copy2)
    verify_demo()
    files = sum(1 for path in DEMO_OUTPUT.rglob("*") if path.is_file())
    payload = sum(path.stat().st_size for path in DEMO_OUTPUT.rglob("*") if path.is_file())
    print(f"Demo output: {display_path(DEMO_OUTPUT)}")
    print(f"Demo files: {files}")
    print(f"Demo payload: {payload} bytes")


def clean_demo() -> None:
    if DEMO_OUTPUT.exists():
        shutil.rmtree(DEMO_OUTPUT)


def verify_demo() -> None:
    index_path = DEMO_OUTPUT / "index.html"
    if not index_path.is_file():
        raise WebBuildError(
            "build/demo/index.html is missing; run make build COMPONENT=demo"
        )
    for path in DEMO_OUTPUT.rglob("*"):
        if path.is_symlink():
            raise WebBuildError(
                f"demo output contains a symbolic link: {display_path(path)}"
            )

    index = index_path.read_text(encoding="utf-8")
    config_position = index.find(f'src="{MOCK_CONFIG}"')
    adapter_position = index.find(f'src="{MOCK_ADAPTER}"')
    app_position = index.find('src="assets/js/namespace.js"')
    if min(config_position, adapter_position, app_position) < 0:
        raise WebBuildError("demo index is missing preview or application script entries")
    if not config_position < adapter_position < app_position:
        raise WebBuildError(
            "preview config and mock adapter must load before the application"
        )

    for preview_file in PREVIEW_SCRIPTS:
        if not (DEMO_OUTPUT / preview_file).is_file():
            raise WebBuildError(f"demo preview file is missing: {preview_file}")

    for _, value in re.findall(
        r"\b(src|href)=[\"']([^\"']+)[\"']", index, flags=re.IGNORECASE
    ):
        if value.startswith(("#", "http://", "https://", "data:")):
            continue
        logical_path = value.split("?", 1)[0].split("#", 1)[0]
        asset = DEMO_OUTPUT / logical_path
        if not asset.is_file():
            raise WebBuildError(f"referenced demo asset is missing: {value}")

    print(
        f"Verified demo files: "
        f"{sum(1 for path in DEMO_OUTPUT.rglob('*') if path.is_file())}"
    )


def verify_source_architecture() -> None:
    index_path = SOURCE_DATA / "index.html"
    if not index_path.is_file():
        raise WebBuildError("source frontend is missing data/index.html")

    forbidden_html = {
        "inline style block": r"<style(?:\s|>)",
        "inline style attribute": r"\sstyle\s*=",
        "inline event handler": r"\son[a-z]+\s*=",
        "inline script block": r"<script(?![^>]*\bsrc\s*=)[^>]*>",
    }
    index_source = index_path.read_text(encoding="utf-8")
    for label, pattern in forbidden_html.items():
        if re.search(pattern, index_source, flags=re.IGNORECASE):
            raise WebBuildError(f"data/index.html contains forbidden {label}")
    if "@include" in index_source:
        raise WebBuildError("data/index.html must be directly browser-readable")
    required_entries = (
        '<div id="app"',
        'assets/js/namespace.js',
        'assets/js/app/shell.js',
        'assets/js/app/router.js',
        'assets/js/main.js',
    )
    if not all(marker in index_source for marker in required_entries):
        raise WebBuildError("data/index.html is missing the application bootstrap")
    if any(marker in index_source for marker in ("appView", "page-network", "loginDialog")):
        raise WebBuildError(
            "data/index.html must not contain shell, page, or dialog implementation"
        )

    html_sources = {path.resolve() for path in SOURCE_DATA.rglob("*.html")}
    unexpected_html = sorted(html_sources - {index_path.resolve()})
    if unexpected_html:
        raise WebBuildError(
            f"unexpected HTML source; keep structure in data/index.html: "
            f"{display_path(unexpected_html[0])}"
        )

    expected_css = {(SOURCE_DATA / relative).resolve() for relative in CSS_SOURCE_FILES}
    actual_css = {path.resolve() for path in SOURCE_DATA.rglob("*.css")}
    missing_css = sorted(expected_css - actual_css)
    if missing_css:
        raise WebBuildError(f"CSS source is missing: {display_path(missing_css[0])}")
    unexpected_css = sorted(actual_css - expected_css)
    if unexpected_css:
        raise WebBuildError(
            f"unexpected CSS source; keep rules in the direct stylesheets: "
            f"{display_path(unexpected_css[0])}"
        )

    for path in sorted(SOURCE_DATA.rglob("*.css")):
        source = path.read_text(encoding="utf-8")
        if re.search(r"\{[^\n{}]+\}", source):
            raise WebBuildError(
                f"CSS rule declarations must be written one per line: "
                f"{display_path(path)}"
            )
        if re.search(r"@import\b", source, flags=re.IGNORECASE):
            raise WebBuildError(
                f"runtime CSS imports are not allowed: {display_path(path)}"
            )
        if "@include" in source:
            raise WebBuildError(
                f"build-time CSS includes are not allowed: {display_path(path)}"
            )

    preview_entry = SOURCE_DATA / MOCK_ADAPTER
    if not preview_entry.is_file():
        raise WebBuildError(f"preview adapter is missing: {display_path(preview_entry)}")
    if "@include" in preview_entry.read_text(encoding="utf-8"):
        raise WebBuildError("preview adapter must be directly browser-readable")

    locale_root = (SOURCE_DATA / "assets/js/i18n").resolve()
    for path in sorted((SOURCE_DATA / "assets/js").rglob("*.js")):
        source = path.read_text(encoding="utf-8")
        if re.search(r"\b(?:innerHTML|outerHTML|insertAdjacentHTML)\b", source):
            raise WebBuildError(
                f"frontend structure must use DOM factories, not HTML sinks: "
                f"{display_path(path)}"
            )
        if locale_root in path.resolve().parents:
            continue
        for line_number, line in enumerate(
            source.splitlines(),
            start=1,
        ):
            svg_path_data = re.match(r'^\s*\["path", \{"(?:d|fill)":', line)
            if len(line) > 140 and not svg_path_data:
                raise WebBuildError(
                    f"JavaScript source line exceeds 140 characters: "
                    f"{display_path(path)}:{line_number}"
                )

    module_root = SOURCE_DATA / "assets/js/modules"
    for path in sorted(module_root.rglob("*.js")):
        source = path.read_text(encoding="utf-8")
        relative = display_path(path)
        if re.search(r"\bfetch\s*\(", source):
            raise WebBuildError(f"frontend module bypasses API client: {relative}")
        if re.search(r"\blocalStorage\b", source):
            raise WebBuildError(f"frontend module bypasses state layer: {relative}")
        if re.search(r"['\"]\/api\/", source):
            raise WebBuildError(f"frontend module hard-codes a REST path: {relative}")


def minify_files(output_dir: Path) -> int:
    count = 0
    for path in sorted(output_dir.rglob("*")):
        if not path.is_file() or path.suffix.lower() not in MINIFY_SUFFIXES:
            continue
        text = path.read_text(encoding="utf-8")
        suffix = path.suffix.lower()
        if suffix == ".html":
            text = minify_html(text)
        elif suffix == ".css":
            text = minify_css(text)
        else:
            text = minify_js(text)
        write_utf8(path, text)
        count += 1
    return count


def gzip_output_files(output_dir: Path) -> int:
    count = 0
    for path in sorted(item for item in output_dir.rglob("*") if item.is_file()):
        compressed_path = path.with_name(f"{path.name}.gz")
        compressed_path.write_bytes(
            gzip.compress(path.read_bytes(), compresslevel=9, mtime=0)
        )
        path.unlink()
        count += 1
    return count


def write_utf8(path: Path, text: str) -> None:
    """Write deterministic LF text on Python versions before Path newline support."""
    with path.open("w", encoding="utf-8", newline="\n") as output:
        output.write(text)


def minify_html(text: str) -> str:
    text = re.sub(r"<!--(?!\[if).*?-->", "", text, flags=re.DOTALL)
    text = re.sub(r">\s+<", "><", text)
    text = re.sub(r"\s{2,}", " ", text)
    return text.strip() + "\n"


def minify_css(text: str) -> str:
    text = strip_js_css_comments(text)
    text = re.sub(r"\s+", " ", text)
    text = re.sub(r"\s*([{}:;,>+~])\s*", r"\1", text)
    text = re.sub(r";}", "}", text)
    return text.strip() + "\n"


def minify_js(text: str) -> str:
    text = strip_js_css_comments(text)
    lines = [line.strip() for line in text.splitlines()]
    result = ""
    for line in (line for line in lines if line):
        needs_separator = (
            bool(result)
            and result[-1] not in "{([,;:"
            and line[0] not in "})],;:."
        )
        result += (" " if needs_separator else "") + line
    return compact_js_whitespace(result) + "\n"


def compact_js_whitespace(text: str) -> str:
    punctuation = set("{}()[],;:=")
    result: list[str] = []
    index = 0
    quote = ""
    escape = False
    while index < len(text):
        char = text[index]
        if quote:
            result.append(char)
            if escape:
                escape = False
            elif char == "\\":
                escape = True
            elif char == quote:
                quote = ""
            index += 1
            continue
        if char in ("'", '"', "`"):
            quote = char
            result.append(char)
            index += 1
            continue
        if char == "/" and starts_js_regex(result):
            index = append_js_regex(text, index, result)
            continue
        if char.isspace():
            next_index = index + 1
            while next_index < len(text) and text[next_index].isspace():
                next_index += 1
            previous = result[-1] if result else ""
            following = text[next_index] if next_index < len(text) else ""
            if previous not in punctuation and following not in punctuation:
                result.append(" ")
            index = next_index
            continue
        result.append(char)
        index += 1
    return "".join(result)


def starts_js_regex(result: list[str]) -> bool:
    previous = "".join(result).rstrip()
    if not previous:
        return True
    if previous[-1] in "([{:,;=!?&|":
        return True
    match = re.search(r"([A-Za-z_$][A-Za-z0-9_$]*)$", previous)
    return bool(match and match.group(1) in {
        "await", "case", "delete", "do", "else", "in", "instanceof",
        "new", "of", "return", "throw", "typeof", "void", "yield",
    })


def append_js_regex(text: str, index: int, result: list[str]) -> int:
    escaped = False
    character_class = False
    result.append(text[index])
    index += 1
    while index < len(text):
        char = text[index]
        result.append(char)
        if escaped:
            escaped = False
        elif char == "\\":
            escaped = True
        elif char == "[":
            character_class = True
        elif char == "]":
            character_class = False
        elif char == "/" and not character_class:
            index += 1
            while index < len(text) and text[index].isalpha():
                result.append(text[index])
                index += 1
            return index
        index += 1
    return index


def strip_js_css_comments(text: str) -> str:
    result: list[str] = []
    index = 0
    quote = ""
    escape = False
    while index < len(text):
        char = text[index]
        next_char = text[index + 1] if index + 1 < len(text) else ""
        if quote:
            result.append(char)
            if escape:
                escape = False
            elif char == "\\":
                escape = True
            elif char == quote:
                quote = ""
            index += 1
            continue
        if char in ("'", '"', "`"):
            quote = char
            result.append(char)
            index += 1
            continue
        if char == "/" and next_char == "*":
            index += 2
            while index + 1 < len(text) and text[index : index + 2] != "*/":
                index += 1
            index += 2
            continue
        if char == "/" and next_char == "/":
            index += 2
            while index < len(text) and text[index] not in "\r\n":
                index += 1
            continue
        if char == "/" and starts_js_regex(result):
            index = append_js_regex(text, index, result)
            continue
        result.append(char)
        index += 1
    return "".join(result)


def display_path(path: Path) -> str:
    try:
        return str(path.relative_to(ROOT))
    except ValueError:
        return str(path)


if __name__ == "__main__":
    raise SystemExit(main())

# Web build

`build_web.py` owns all frontend source processing and verification. The source HTML, CSS, and preview adapter are directly browser-readable; the tool validates them and writes one selected output:

- `build/web/`: excludes preview, minifies assets, creates deterministic gzip-only firmware-embedded input, reports output sizes, and verifies references.
- `build/demo/`: retains preview flags and the mock API adapter as ordinary static files for `file://`, local HTTP hosting, and GitHub Pages.

`data/index.html` is a minimal bootstrap that can be opened directly with `file://`; ordered local scripts mount the app shell and current page, and the preview adapter is enabled by default. The HTML, CSS, page modules, and `assets/js/preview/mockApi.js` are direct source files with no include layer. The web target removes the marked preview block and preview assets; the demo target copies the source as an independently publishable preview.

The two targets are independent outputs. This tool never builds, verifies, removes, or flashes ESP32 images.

Run from the project root:

```bash
make build COMPONENT=web
make verify COMPONENT=web
make clean COMPONENT=web
```

Use the same commands with `COMPONENT=demo` for the static demo:

```bash
make build COMPONENT=demo
make verify COMPONENT=demo
make clean COMPONENT=demo
```

The underlying tool selects the output with `--target web|demo`; normal project usage should go through Make.

After changing the web output, an existing ESP manifest may no longer match it. Run `make build COMPONENT=esp` to create a matching bundled firmware image and manifest before flashing.

Standard-library unit tests cover preview stripping/leakage, minifier literal
boundaries, and deterministic gzip output. They run through the canonical
`tools/native-test/test_native.sh` entry and can also be run directly:

```bash
python3 -m unittest discover -s tests/tools -p 'test_*.py' -v
```

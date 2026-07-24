import gzip
import importlib.util
import tempfile
import unittest
from pathlib import Path
from unittest import mock


PROJECT = Path(__file__).resolve().parents[2]


def load_tool(name: str, relative: str):
    spec = importlib.util.spec_from_file_location(name, PROJECT / relative)
    module = importlib.util.module_from_spec(spec)
    assert spec.loader is not None
    spec.loader.exec_module(module)
    return module


web = load_tool("build_web_under_test", "tools/web-build/build_web.py")


class WebBuildTest(unittest.TestCase):
    def setUp(self):
        self.temporary = tempfile.TemporaryDirectory()
        self.root = Path(self.temporary.name)
        self.source = self.root / "data"
        self.output = self.root / "web"
        self.demo = self.root / "demo"
        self.patch = mock.patch.multiple(
            web,
            SOURCE_DATA=self.source,
            WEB_OUTPUT=self.output,
            DEMO_OUTPUT=self.demo,
        )
        self.patch.start()
        self.architecture_patch = mock.patch.object(
            web, "verify_source_architecture"
        )
        self.architecture_patch.start()

    def tearDown(self):
        self.architecture_patch.stop()
        self.patch.stop()
        self.temporary.cleanup()

    def write_source(self, preview_blocks: int = 1):
        self.source.mkdir(parents=True)
        block = (
            "<!-- PREVIEW START: test -->"
            '<script src="assets/js/preview/config.js"></script>'
            '<script src="assets/js/preview/mockApi.js"></script>'
            "<!-- PREVIEW END -->"
        )
        (self.source / "index.html").write_text(
            "<html><body>"
            + block * preview_blocks
            + '<script src="assets/js/app.js"></script>'
            + "</body></html>",
            encoding="utf-8",
        )
        app = self.source / "assets/js/app.js"
        app.parent.mkdir(parents=True)
        app.write_text("const ready = true;\n", encoding="utf-8")
        preview = self.source / web.PREVIEW_DIRECTORY
        preview.mkdir(parents=True)
        (preview / "config.js").write_text("preview config", encoding="utf-8")
        (preview / "mockApi.js").write_text("preview mock", encoding="utf-8")

    def test_preview_block_must_exist_exactly_once(self):
        self.write_source(preview_blocks=0)
        with self.assertRaisesRegex(web.WebBuildError, "exactly one preview"):
            web.build_web()

        self.temporary.cleanup()
        self.temporary = tempfile.TemporaryDirectory()
        self.root = Path(self.temporary.name)
        self.source = self.root / "data"
        self.output = self.root / "web"
        self.demo = self.root / "demo"
        self.patch.stop()
        self.patch = mock.patch.multiple(
            web,
            SOURCE_DATA=self.source,
            WEB_OUTPUT=self.output,
            DEMO_OUTPUT=self.demo,
        )
        self.patch.start()
        self.write_source(preview_blocks=2)
        with self.assertRaisesRegex(web.WebBuildError, "exactly one preview"):
            web.build_web()

    def test_preview_directory_and_entries_never_reach_web_output(self):
        self.write_source()
        web.build_web()

        self.assertFalse((self.output / web.PREVIEW_DIRECTORY).exists())
        index = gzip.decompress(
            (self.output / "index.html.gz").read_bytes()
        ).decode("utf-8")
        self.assertNotIn("PREVIEW START", index)
        self.assertNotIn("assets/js/preview", index)

        leaked = self.output / web.PREVIEW_DIRECTORY
        leaked.mkdir(parents=True)
        with self.assertRaisesRegex(web.WebBuildError, "preview directory"):
            web.verify_web()

        leaked.rmdir()
        (self.output / "index.html.gz").write_bytes(
            gzip.compress(
                b'<script src="assets/js/preview/mockApi.js"></script>',
                mtime=0,
            )
        )
        with self.assertRaisesRegex(web.WebBuildError, "preview entry"):
            web.verify_web()

    def test_js_minifier_preserves_literal_boundaries(self):
        source = r'''
            const url = "https://example.test/a//b"; // remove this
            const css = '/* literal */';
            const template = `line // literal ${"/* nested literal */"}`;
            const matcher = /https?:\/\/[^/]+\/a\/\/*/g;
            /* remove this block */
            const quotient = 8 / 2;
        '''
        result = web.minify_js(source)

        self.assertIn('"https://example.test/a//b"', result)
        self.assertIn("'/* literal */'", result)
        self.assertIn('`line // literal ${"/* nested literal */"}`', result)
        self.assertIn(r"/https?:\/\/[^/]+\/a\/\/*/g", result)
        self.assertIn("8 / 2", result)
        self.assertNotIn("remove this", result)

    def test_gzip_output_is_deterministic(self):
        left = self.root / "left"
        right = self.root / "right"
        for directory in (left, right):
            directory.mkdir()
            (directory / "asset.js").write_bytes(b"const value = 1;\n")

        web.gzip_output_files(left)
        web.gzip_output_files(right)

        self.assertEqual(
            (left / "asset.js.gz").read_bytes(),
            (right / "asset.js.gz").read_bytes(),
        )


if __name__ == "__main__":
    unittest.main()

import gzip
import importlib.util
import json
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


release = load_tool(
    "build_release_under_test", "tools/release-build/build_release.py"
)


class ReleaseBuildTest(unittest.TestCase):
    def setUp(self):
        self.temporary = tempfile.TemporaryDirectory()
        self.root = Path(self.temporary.name)
        self.web = self.root / "web"
        self.images = self.root / "esp-image"
        self.manifest = self.images / "manifest.json"
        self.patch = mock.patch.multiple(
            release,
            WEB_OUTPUT=self.web,
            IMAGE_OUTPUT=self.images,
            MANIFEST_PATH=self.manifest,
        )
        self.patch.start()

    def tearDown(self):
        self.patch.stop()
        self.temporary.cleanup()

    def write_valid_release(self):
        self.web.mkdir(parents=True, exist_ok=True)
        (self.web / "index.html.gz").write_bytes(
            gzip.compress(b"<html></html>\n", mtime=0)
        )
        self.images.mkdir(parents=True, exist_ok=True)
        layout = (
            (0x0, "bootloader.bin", b"B" * 16),
            (0x8000, "partitions.bin", b"P" * 16),
            (0xE000, "boot_app0.bin", b"A" * 16),
            (release.APP_OFFSET, "firmware.bin", b"F" * 32),
        )
        images = []
        for offset, name, content in layout:
            path = self.images / name
            path.write_bytes(content)
            images.append(
                {
                    "offset": hex(offset),
                    "file": name,
                    "size": len(content),
                    "sha256": release.sha256(path),
                }
            )
        payload_size = sum(
            path.stat().st_size for path in self.web.rglob("*.gz")
        )
        manifest = {
            "schema": 4,
            "environment": release.SUPPORTED_ENVIRONMENT,
            "app_partition": "app0",
            "app_offset": release.APP_OFFSET,
            "app_size": release.APP_SIZE,
            "firmware_size": 32,
            "app_available_size": release.APP_SIZE - 32,
            "frontend_delivery": "embedded",
            "frontend_file_count": 1,
            "frontend_payload_size": payload_size,
            "user_data_partition": "userdata",
            "user_data_offset": release.USER_DATA_OFFSET,
            "user_data_size": release.USER_DATA_SIZE,
            "user_data_reserve_bytes": 64 * 1024,
            "user_nvs_partition": "user_nvs",
            "user_nvs_offset": release.USER_NVS_OFFSET,
            "user_nvs_size": release.USER_NVS_SIZE,
            "web_sha256": release.tree_sha256(self.web),
            "images": images,
        }
        self.write_manifest(manifest)
        return manifest

    def write_manifest(self, manifest):
        self.manifest.write_text(
            json.dumps(manifest, sort_keys=True) + "\n",
            encoding="utf-8",
        )

    def test_partition_csv_parsing_and_alignment(self):
        path = self.root / "partitions.csv"
        path.write_text(
            "# Name, Type, SubType, Offset, Size\n"
            "nvs,data,nvs,0x9000,20K\n"
            "app0,app,ota_0,,1M\n"
            "userdata,data,spiffs,,64K\n",
            encoding="utf-8",
        )

        partitions = release.parse_partitions(path)

        self.assertEqual(partitions[0]["offset"], 0x9000)
        self.assertEqual(partitions[0]["size"], 20 * 1024)
        self.assertEqual(partitions[1]["offset"], 0x10000)
        self.assertEqual(partitions[1]["size"], 1024 * 1024)
        self.assertEqual(partitions[2]["offset"], 0x110000)
        self.assertEqual(partitions[2]["size"], 64 * 1024)

        path.write_text("broken,data,nvs\n", encoding="utf-8")
        with self.assertRaisesRegex(release.ReleaseError, "invalid partition"):
            release.parse_partitions(path)

    def test_release_verification_rejects_overlap_and_user_partition_images(self):
        manifest = self.write_valid_release()
        manifest["images"][1]["offset"] = "0x8"
        self.write_manifest(manifest)
        with self.assertRaisesRegex(release.ReleaseError, "overlap"):
            release.verify_release()

        manifest = self.write_valid_release()
        unsafe = self.images / "unsafe.bin"
        unsafe.write_bytes(b"U" * 16)
        manifest["images"].append(
            {
                "offset": hex(release.USER_DATA_OFFSET),
                "file": unsafe.name,
                "size": unsafe.stat().st_size,
                "sha256": release.sha256(unsafe),
            }
        )
        self.write_manifest(manifest)
        with self.assertRaisesRegex(release.ReleaseError, "overwrite user data"):
            release.verify_release()

        manifest = self.write_valid_release()
        unsafe = self.images / "unsafe-nvs.bin"
        unsafe.write_bytes(b"N" * 16)
        manifest["images"].append(
            {
                "offset": hex(release.USER_NVS_OFFSET),
                "file": unsafe.name,
                "size": unsafe.stat().st_size,
                "sha256": release.sha256(unsafe),
            }
        )
        self.write_manifest(manifest)
        with self.assertRaisesRegex(
            release.ReleaseError, "overwrite user settings"
        ):
            release.verify_release()

    def test_manifest_schema_hash_and_corruption_are_rejected(self):
        manifest = self.write_valid_release()
        self.assertEqual(release.verify_release()["schema"], 4)

        manifest["schema"] = 999
        self.write_manifest(manifest)
        with self.assertRaisesRegex(release.ReleaseError, "manifest schema"):
            release.verify_release()

        manifest = self.write_valid_release()
        (self.web / "index.html.gz").write_bytes(
            gzip.compress(b"<html>changed</html>\n", mtime=0)
        )
        with self.assertRaisesRegex(release.ReleaseError, "no longer matches"):
            release.verify_release()

        manifest = self.write_valid_release()
        (self.images / "firmware.bin").write_bytes(b"corrupted")
        with self.assertRaisesRegex(release.ReleaseError, "size mismatch"):
            release.verify_release()

        self.manifest.write_text("{not json", encoding="utf-8")
        with self.assertRaisesRegex(release.ReleaseError, "invalid JSON"):
            release.verify_release()

    def test_path_escape_and_unsupported_environment_are_rejected(self):
        manifest = self.write_valid_release()
        outside = self.root / "escape.bin"
        outside.write_bytes(b"escape")
        manifest["images"].append(
            {
                "offset": "0x180000",
                "file": "../escape.bin",
                "size": outside.stat().st_size,
                "sha256": release.sha256(outside),
            }
        )
        self.write_manifest(manifest)
        with self.assertRaisesRegex(release.ReleaseError, "missing or unsafe"):
            release.verify_release()

        with self.assertRaisesRegex(release.ReleaseError, "only verified"):
            release.require_supported_environment("unreviewed_board")

    def test_tree_hash_is_deterministic_and_content_sensitive(self):
        left = self.root / "left"
        right = self.root / "right"
        left.mkdir()
        right.mkdir()
        (left / "a.txt").write_bytes(b"A")
        (left / "b.txt").write_bytes(b"B")
        (right / "b.txt").write_bytes(b"B")
        (right / "a.txt").write_bytes(b"A")

        self.assertEqual(
            release.tree_sha256(left),
            release.tree_sha256(right),
        )

        (right / "a.txt").write_bytes(b"changed")
        self.assertNotEqual(
            release.tree_sha256(left),
            release.tree_sha256(right),
        )


if __name__ == "__main__":
    unittest.main()

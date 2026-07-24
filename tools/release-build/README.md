# ESP32 release build

`build_release.py` owns ESP32 image construction, manifest verification, and flashing. It consumes the already processed `build/web/` tree and writes only `build/esp-image/`; frontend source processing belongs to `tools/web-build/`.

## Input and output

```text
build/
├── web/                 Existing verified gzip-only embedded input
├── esp-generated/       Generated C++ asset header used while compiling
└── esp-image/
    ├── bootloader.bin
    ├── partitions.bin
    ├── boot_app0.bin
    ├── firmware.bin
    └── manifest.json    Flash offsets, settings, sizes, and SHA-256 hashes
```

The build converts `build/web/` into a generated C++ byte table, compiles that table into `firmware.bin`, and records the frontend file count and gzip payload size in the manifest. There is no standalone frontend filesystem image. The manifest also records the separate `userdata` and `user_nvs` ranges, and verification rejects any release image that overlaps either range. Rebuilding the web output does not remove ESP32 images, but verification rejects an older manifest until matching ESP32 images are rebuilt.

## Usage

Run from the project root:

```bash
make build COMPONENT=esp
make verify COMPONENT=esp
make clean COMPONENT=esp
```

`make build COMPONENT=esp` first asks the separate web tool to verify existing `build/web/`, then builds a firmware image containing those assets. For an end-to-end build or verification, use:

```bash
make build
make verify
```

After confirming the board's current serial port, flash verified images already present under `build/esp-image/`:

```bash
make flash PORT=/dev/ttyACM0
```

To clean both generated outputs, rebuild web and ESP32 images, verify them, and flash in one command:

```bash
make deploy PORT=/dev/ttyACM0
```

The deploy target validates that `PORT` was supplied before cleaning any output. It never guesses or reuses a historical serial port.

The flash command does not rebuild or read images from `.pio/`. It verifies every image against `manifest.json`, then writes the discrete bootloader, partition, and bundled application images from `build/esp-image/`. There are deliberately no `userdata` or `user_nvs` images. Using the verified discrete offsets preserves system NVS, user settings, and user files, unlike flashing a padded factory image at offset zero.

## Requirements and limitations

- Python 3 and PlatformIO CLI are required.
- The release image layout is currently verified only for `firebeetle2_esp32c6`.
- `PORT` must be the currently confirmed serial device; stored historical ports are not accepted as proof.
- `build/` is generated and ignored by Git.

Standard-library unit tests cover partition parsing, image overlap and protected
partition rejection, manifest schema/hash/corruption, path containment,
supported environments, and deterministic tree hashes. They run through the
canonical `tools/native-test/test_native.sh` entry.

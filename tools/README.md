# Development tools

The `tools/` directory is organized into separate directories by function. Run all commands from the project root.

| Directory | Purpose | Entry point |
| --- | --- | --- |
| [`native-test/`](native-test/) | Validate pure C++ APIs, configuration, and route contracts on the development host | `native-test/test_native.sh` |
| [`web-test/`](web-test/) | Run source frontend lifecycle and API-boundary contracts in local headless Chrome or Edge | `web-test/run.py` |
| [`web-build/`](web-build/) | Build and verify `data/` as either gzip-only embedded input under `build/web/` or a mock-powered static site under `build/demo/` | `web-build/build_web.py` |
| [`release-build/`](release-build/) | Build, verify, and flash ESP32 images under `build/esp-image/` using existing `build/web/` | `release-build/build_release.py` |
| [`serial-monitor/`](serial-monitor/) | Capture ESP32 serial output for a bounded duration | `serial-monitor/monitor_serial.py` |

See the `README.md` in each function directory for requirements, options, and limitations.

#!/usr/bin/env python3
"""Install a Qt 6 desktop kit from the official online repository.

aqtinstall 3.3 cannot install Qt 6.11+ because those releases moved to
per-architecture metadata folders on the download server:

    online/qtsdkrepository/windows_x86/desktop/qt6_<digits>/
        qt6_<digits>_<kit>/Updates.xml
        qt.qt6.<digits>.<arch>/<version><archive>.7z           (base package)
        qt.qt6.<digits>.addons.<module>.<arch>/<version><archive>.7z

This script reads Updates.xml for the requested kit, downloads the base
package and the requested add-on packages, and extracts the archives into
<output>/<version>/<kit>, which is the directory to pass to CMake as
CMAKE_PREFIX_PATH (and to put its bin/ on PATH when running the host).
Requires py7zr. Standard library only otherwise.
"""

from __future__ import annotations

import argparse
import json
import os
import shutil
import sys
import tempfile
import time
import urllib.error
import urllib.request

try:
    import defusedxml.ElementTree as ET
except ImportError:  # defusedxml is installed alongside py7zr in CI
    import xml.etree.ElementTree as ET

DEFAULT_MIRROR = "https://download.qt.io"

# Files that prove a module was extracted correctly.
MODULE_CHECKS = {
    "qtquick3d": [
        "lib/cmake/Qt6Quick3D/Qt6Quick3DConfig.cmake",
        "bin/Qt6Quick3D.dll",
        "qml/QtQuick3D",
    ],
    "qtshadertools": [
        "lib/cmake/Qt6ShaderTools/Qt6ShaderToolsConfig.cmake",
        "bin/Qt6ShaderTools.dll",
    ],
    "qtquicktimeline": [
        "lib/cmake/Qt6QuickTimeline/Qt6QuickTimelineConfig.cmake",
        "qml/QtQuick/Timeline",
    ],
    "qtimageformats": [
        "plugins/imageformats/qjpeg.dll",
    ],
    "qtsvg": [
        "bin/Qt6Svg.dll",
    ],
    "qt5compat": [
        "lib/cmake/Qt6Core5Compat/Qt6Core5CompatConfig.cmake",
    ],
}

BASE_CHECKS = [
    "bin/Qt6Core.dll",
    "bin/Qt6Gui.dll",
    "bin/Qt6Qml.dll",
    "bin/Qt6Quick.dll",
    "bin/Qt6Network.dll",
    "bin/moc.exe",
    "bin/rcc.exe",
    "bin/qmlcachegen.exe",
    "lib/cmake/Qt6/Qt6Config.cmake",
]

MARKER = ".nyx-qt-install.json"


def log(message: str) -> None:
    print(f"[install_qt] {message}", flush=True)


def download(url: str, destination: str, attempts: int = 3) -> None:
    last_error: Exception | None = None
    for attempt in range(1, attempts + 1):
        try:
            request = urllib.request.Request(url, headers={"User-Agent": "nyx-install-qt/1"})
            with urllib.request.urlopen(request, timeout=120) as response:
                total = int(response.headers.get("Content-Length") or 0)
                with open(destination, "wb") as handle:
                    shutil.copyfileobj(response, handle, length=1024 * 1024)
            size = os.path.getsize(destination)
            if total and size != total:
                raise IOError(f"short download: got {size} of {total} bytes")
            return
        except Exception as error:  # noqa: BLE001 - retried and re-raised below
            last_error = error
            log(f"download attempt {attempt}/{attempts} failed for {url}: {error}")
            time.sleep(2 * attempt)
    raise SystemExit(f"failed to download {url}: {last_error}")


def fetch(url: str, attempts: int = 3) -> bytes:
    last_error: Exception | None = None
    for attempt in range(1, attempts + 1):
        try:
            request = urllib.request.Request(url, headers={"User-Agent": "nyx-install-qt/1"})
            with urllib.request.urlopen(request, timeout=60) as response:
                return response.read()
        except urllib.error.HTTPError as error:
            if error.code == 404:
                raise SystemExit(f"not found on the Qt repository: {url}") from error
            last_error = error
        except Exception as error:  # noqa: BLE001
            last_error = error
        log(f"fetch attempt {attempt}/{attempts} failed for {url}: {last_error}")
        time.sleep(2 * attempt)
    raise SystemExit(f"failed to fetch {url}: {last_error}")


def required_files(modules: list[str]) -> list[str]:
    wanted = list(BASE_CHECKS)
    for module in modules:
        wanted.extend(MODULE_CHECKS.get(module, []))
    return wanted


def verify(kit_dir: str, modules: list[str]) -> list[str]:
    return [
        relative
        for relative in required_files(modules)
        if not os.path.exists(os.path.join(kit_dir, *relative.split("/")))
    ]


def marker_payload(version: str, arch: str, modules: list[str]) -> dict:
    return {"version": version, "arch": arch, "modules": sorted(modules)}


def read_marker(kit_dir: str) -> dict | None:
    try:
        with open(os.path.join(kit_dir, MARKER), encoding="utf-8") as handle:
            return json.load(handle)
    except (OSError, ValueError):
        return None


def main() -> int:
    parser = argparse.ArgumentParser(description=__doc__.splitlines()[0])
    parser.add_argument("--version", default="6.12.1", help="Qt version, e.g. 6.12.1")
    parser.add_argument("--arch", default="win64_msvc2022_64", help="Qt architecture, e.g. win64_msvc2022_64")
    parser.add_argument("--modules", nargs="*", default=[], help="add-on modules, e.g. qtquick3d qtshadertools")
    parser.add_argument("--output", required=True, help="installation root; the kit lands in <output>/<version>/<kit>")
    parser.add_argument("--mirror", default=DEFAULT_MIRROR, help="Qt download mirror root")
    args = parser.parse_args()

    version = args.version
    parts = version.split(".")
    if len(parts) < 2 or not all(part.isdigit() for part in parts[:2]):
        raise SystemExit(f"unsupported Qt version: {version}")
    major = parts[0]
    digits = "".join(parts[:3])
    arch = args.arch
    kit = arch[len("win64_"):] if arch.startswith("win64_") else arch

    repo = (
        f"{args.mirror.rstrip('/')}/online/qtsdkrepository/windows_x86/desktop/"
        f"qt{major}_{digits}/qt{major}_{digits}_{kit}"
    )
    updates_url = f"{repo}/Updates.xml"
    kit_dir = os.path.join(os.path.abspath(args.output), version, kit)
    modules = [module for module in args.modules if module]

    payload = marker_payload(version, arch, modules)
    if read_marker(kit_dir) == payload:
        missing = verify(kit_dir, modules)
        if not missing:
            log(f"Qt {version} ({arch}) already installed at {kit_dir}")
            return 0
        log(f"existing installation is incomplete (missing {', '.join(missing)}); reinstalling")

    log(f"reading repository metadata from {updates_url}")
    try:
        root = ET.fromstring(fetch(updates_url))
    except ET.ParseError as error:
        raise SystemExit(f"cannot parse {updates_url}: {error}") from error

    packages: dict[str, tuple[str, list[str]]] = {}
    for entry in root.findall("PackageUpdate"):
        name = entry.findtext("Name")
        entry_version = entry.findtext("Version")
        archives = entry.findtext("DownloadableArchives")
        if not name or not entry_version or not archives:
            continue
        archive_list = [item.strip() for item in archives.split(",") if item.strip()]
        if archive_list:
            packages[name] = (entry_version, archive_list)

    base_name = f"qt.qt{major}.{digits}.{arch}"
    if base_name not in packages:
        raise SystemExit(f"the repository has no base package {base_name} for Qt {version} ({arch})")

    selected: list[str] = [base_name]
    for module in modules:
        addon = f"qt.qt{major}.{digits}.addons.{module}.{arch}"
        if addon not in packages:
            known = sorted(name for name in packages if f".addons.{module}." in name and name.endswith(arch))
            hint = f" (found: {', '.join(known)})" if known else ""
            raise SystemExit(f"add-on module {module} is not available for Qt {version} ({arch}){hint}")
        selected.append(addon)

    try:
        import py7zr  # imported lazily so --help works without it
    except ImportError as error:
        raise SystemExit("py7zr is required (python -m pip install py7zr)") from error

    os.makedirs(kit_dir, exist_ok=True)
    staging = tempfile.mkdtemp(prefix="nyx-qt-")
    started = time.time()
    try:
        for package in selected:
            package_version, archives = packages[package]
            for archive in archives:
                url = f"{repo}/{package}/{package_version}{archive}"
                local = os.path.join(staging, archive)
                log(f"downloading {package.split('.', 3)[-1]}/{archive}")
                download(url, local)
                with py7zr.SevenZipFile(local, "r") as bundle:
                    for member in bundle.getnames():
                        normalized = member.replace("\\", "/")
                        if normalized.startswith("/") or ".." in normalized.split("/"):
                            raise SystemExit(f"refusing unsafe archive member {member!r} in {url}")
                    bundle.extractall(path=kit_dir)
                os.remove(local)
                log("  extracted")
    finally:
        shutil.rmtree(staging, ignore_errors=True)

    missing = verify(kit_dir, modules)
    if missing:
        raise SystemExit(f"Qt installation at {kit_dir} is incomplete; missing: {', '.join(missing)}")

    with open(os.path.join(kit_dir, MARKER), "w", encoding="utf-8") as handle:
        json.dump(payload, handle)
    log(f"installed Qt {version} ({arch}) into {kit_dir} in {time.time() - started:.1f}s")
    return 0


if __name__ == "__main__":
    sys.exit(main())

#!/usr/bin/env python3
"""Exercise a real TriForge **debug APK** on a disposable Android emulator.

No credentials or real devices. Requires ADB and an already launched x86_64 AVD.
All interaction goes through Android's actual widgets, not a fake JNI test harness.
"""
from __future__ import annotations

import argparse
import hashlib
import json
import os
from pathlib import Path
import re
import shutil
import struct
import subprocess
import sys
import time
import xml.etree.ElementTree as ET
import zlib

PACKAGE = "com.expstudio.triforge"
ACTIVITY = PACKAGE + "/.MainActivity"
ACTIVE_PROJECT = "files/projects-v1/last-opened.id"
PROJECT_ID = re.compile(r"[0-9a-f]{8}-[0-9a-f]{4}-[0-9a-f]{4}-[0-9a-f]{4}-[0-9a-f]{12}\Z")
BOUNDS = re.compile(r"\[(\d+),(\d+)\]\[(\d+),(\d+)\]\Z")
DETAILS = re.compile(r"^(?:Exp_studio · )?(\d+) entities · (?:CPU )?([0-9.,]+) ms(?: · (\d+)× SSAA)?(?: · .*)?$")
PNG = b"\x89PNG\r\n\x1a\n"


class SmokeError(RuntimeError):
    pass


def require(condition, message):
    if not condition:
        raise SmokeError(message)


def rect(node):
    match = BOUNDS.fullmatch(node.attrib.get("bounds", ""))
    if not match:
        raise SmokeError("Unexpected UI widget bounds")
    x0, y0, x1, y1 = map(int, match.groups())
    require(x1 > x0 and y1 > y0, "Empty UI widget bounds")
    return x0, y0, x1, y1


def visible_bounds(node):
    try:
        rect(node)
        return True
    except SmokeError:
        return False


def app_nodes(root):
    return [n for n in root.iter("node") if n.get("package") == PACKAGE]


def scene_details(root):
    for n in app_nodes(root):
        m = DETAILS.fullmatch(" ".join(n.get("text", "").split()))
        if m:
            return int(m[1]), float(m[2].replace(",", ".")), int(m[3] or 1)
    return None


def entity_rows(project):
    """Check the real autosave format; NEXT is monotonic even after Undo."""
    require(0 < len(project) <= 4 * 1024 * 1024, "Invalid autosave size")
    lines = project.decode("utf-8").splitlines()
    require(len(lines) >= 4 and re.fullmatch(r"TFSCENE [1-4]", lines[0]),
            "Invalid TriForge project header")
    require(re.fullmatch(r"NEXT \d+", lines[1]) and re.fullmatch(r"SELECTION \d+", lines[2])
            and re.fullmatch(r"ENTITIES \d+", lines[3]), "Invalid project metadata")
    count = int(lines[3].split()[1])
    rows = tuple(lines[4:])
    require(count <= 1024 and len(rows) == count and all(re.match(r'^E \d+ \d+ "', s) for s in rows),
            "Invalid entity rows")
    return rows


def png_pixels(data):
    """Decode bounded, noninterlaced RGB/RGBA8 device screenshots with CRC validation."""
    require(data.startswith(PNG), "Screenshot is not PNG")
    pos, width, height, channels = 8, 0, 0, 0
    compressed = bytearray()
    ended = False
    while pos + 12 <= len(data):
        size, kind = struct.unpack_from(">I4s", data, pos)
        pos += 8
        require(size <= 40_000_000 and pos + size + 4 <= len(data), "Invalid PNG chunk")
        chunk = data[pos:pos + size]
        crc, = struct.unpack_from(">I", data, pos + size)
        require(zlib.crc32(kind + chunk) == crc, "PNG checksum mismatch")
        pos += size + 4
        if kind == b"IHDR":
            require(size == 13 and not width, "Invalid PNG header")
            width, height, depth, color, comp, filt, interlace = struct.unpack(">IIBBBBB", chunk)
            require(0 < width <= 8192 and 0 < height <= 8192 and width * height <= 16_777_216,
                    "Unexpected screenshot dimensions")
            require(depth == 8 and color in (2, 6) and comp == filt == interlace == 0,
                    "Expected noninterlaced RGB/RGBA8 screenshot")
            channels = 4 if color == 6 else 3
        elif kind == b"IDAT":
            compressed.extend(chunk)
            require(len(compressed) <= 40_000_000, "Screenshot data too large")
        elif kind == b"IEND":
            ended = True
            break
    require(ended and width and compressed, "Incomplete PNG screenshot")
    stride = width * channels
    expected = height * (stride + 1)
    decoder = zlib.decompressobj()
    raw = decoder.decompress(compressed, expected + 1)
    require(len(raw) == expected and decoder.eof and not decoder.unconsumed_tail,
            "Unexpected decompressed PNG size")
    # Most emulator screenshots use filter 0 or 1, but support all PNG row filters.
    pixels = bytearray()
    prev = bytearray(stride)
    offset = 0
    for _ in range(height):
        kind = raw[offset]
        row = bytearray(raw[offset + 1:offset + 1 + stride])
        require(kind <= 4, "Unknown PNG row filter")
        if kind:
            for i in range(stride):
                a = row[i - channels] if i >= channels else 0
                b = prev[i]
                c = prev[i - channels] if i >= channels else 0
                if kind == 1:
                    predictor = a
                elif kind == 2:
                    predictor = b
                elif kind == 3:
                    predictor = (a + b) // 2
                else:
                    p = a + b - c
                    pa, pb, pc = abs(p - a), abs(p - b), abs(p - c)
                    predictor = a if pa <= pb and pa <= pc else b if pb <= pc else c
                row[i] = (row[i] + predictor) & 255
        pixels.extend(row)
        prev = row
        offset += stride + 1
    return width, height, channels, pixels


def preview_signature(png, area):
    width, height, channels, pixels = png_pixels(png)
    x0, y0, x1, y1 = area
    require(x0 >= 0 and y0 >= 0 and x1 <= width and y1 <= height
            and x1 - x0 >= 120 and y1 - y0 >= 120, "Viewport not fully visible")
    # Sample the inner 80% to exclude view borders/letterboxing. Nontrivial,
    # varied colors distinguish the actual scene from an empty dark fallback.
    samples = bytearray()
    for y in range(64):
        py = y0 + int((.1 + .8 * (y + .5) / 64) * (y1 - y0))
        for x in range(64):
            px = x0 + int((.1 + .8 * (x + .5) / 64) * (x1 - x0))
            i = (py * width + px) * channels
            samples.extend(pixels[i:i + 3])
    colors = len({bytes(samples[i:i + 3]) for i in range(0, len(samples), 3)})
    require(colors >= 32, f"Viewport appears blank or unrendered ({colors} sampled colors)")
    return {"size": [width, height], "bounds": list(area), "sampled_colors": colors,
            "sample_sha256": hashlib.sha256(samples).hexdigest()}


class Emulator:
    def __init__(self, adb, serial, directory, seconds):
        self.adb = adb
        self.serial = serial
        self.directory = directory
        self.deadline = time.monotonic() + seconds
        self.remote_xml = f"/data/local/tmp/triforge-ui-{os.getpid()}.xml"
        self.last_xml = None
        self.verified_disposable = False

    def call(self, *args, timeout=30):
        remaining = self.deadline - time.monotonic()
        require(remaining > 0, "Overall smoke timeout")
        try:
            proc = subprocess.run([self.adb, "-s", self.serial, *args], stdout=subprocess.PIPE,
                                  stderr=subprocess.PIPE, timeout=min(timeout, remaining), check=False)
        except subprocess.TimeoutExpired as e:
            raise SmokeError("ADB command timed out: " + " ".join(args[:3])) from e
        if proc.returncode:
            error = proc.stderr.decode("utf-8", "replace").strip()
            raise SmokeError("ADB failure: " + " ".join(args[:3]) + ": " + error[-500:])
        return proc.stdout

    def shell(self, *args, timeout=30):
        return self.call("shell", *args, timeout=timeout).decode("utf-8", "replace").strip()

    def until(self, description, predicate, seconds=100):
        end = min(self.deadline, time.monotonic() + seconds)
        last_error = ""
        while time.monotonic() < end:
            try:
                result = predicate()
                if result:
                    return result
            except (SmokeError, ET.ParseError, UnicodeError) as e:
                last_error = str(e)
            time.sleep(.6)
        raise SmokeError(f"Timed out waiting for {description}" + (": " + last_error if last_error else ""))

    def boot(self):
        require(re.fullmatch(r"emulator-\d{4,5}", self.serial), "Only an Android emulator serial is allowed")
        self.until("emulator boot", lambda: self.shell("getprop", "sys.boot_completed") == "1", seconds=180)
        require(self.shell("getprop", "ro.kernel.qemu") == "1"
                or self.shell("getprop", "ro.boot.qemu") == "1",
                "Refusing to reset data: device does not identify as an emulator")
        require("x86_64" in self.shell("getprop", "ro.product.cpu.abilist").split(","),
                "CI smoke requires the x86_64 emulator ABI")
        self.verified_disposable = True
        print("Emulator booted:", self.serial, self.shell("getprop", "ro.build.version.sdk"), flush=True)

    def install(self, apk):
        result = self.call("install", "-r", str(apk), timeout=120).decode("utf-8", "replace")
        require("Success" in result, "APK install did not return Success: " + result[-500:])

    def reset_test_app(self):
        require(self.verified_disposable, "Emulator not verified")
        # No unrelated package or system data is touched.
        require(self.shell("pm", "clear", PACKAGE) == "Success", "Test app data reset failed")

    def launch(self):
        self.shell("am", "force-stop", PACKAGE)
        answer = self.shell("am", "start", "-W", "-n", ACTIVITY, timeout=60)
        require("Status: ok" in answer and "Error:" not in answer, "MainActivity launch failed: " + answer[-500:])

    def xml(self):
        # Remove stale output first: uiautomator can report errors with exit 0.
        self.shell("rm", "-f", self.remote_xml)
        self.shell("uiautomator", "dump", self.remote_xml, timeout=25)
        raw = self.call("exec-out", "cat", self.remote_xml, timeout=15)
        require(0 < len(raw) < 4 * 1024 * 1024, "Empty/oversized UI dump")
        doc = ET.fromstring(raw)
        self.last_xml = raw
        require(doc.tag == "hierarchy" and bool(app_nodes(doc)), "TriForge UI is not foreground")
        return doc

    def project(self):
        marker = self.call("exec-out", "run-as", PACKAGE, "cat", ACTIVE_PROJECT, timeout=12).decode("utf-8").strip()
        require(PROJECT_ID.fullmatch(marker), "Active project marker missing or invalid UUID")
        raw = self.call("exec-out", "run-as", PACKAGE, "cat", f"files/projects-v1/{marker}/scene.tfproj", timeout=12)
        entity_rows(raw)  # Reject bad/missing data, including run-as diagnostics.
        return raw

    def wait_scene(self, count=None, ssaa=None, first=False):
        def probe():
            root = self.xml()
            details = scene_details(root)
            if not details or (count is not None and details[0] != count):
                return None
            if (first and details[1] <= 0) or (ssaa is not None and details[2] != ssaa):
                return None
            project = self.project()
            rows = entity_rows(project)
            return (details, project) if len(rows) == details[0] else None
        return self.until(f"rendered scene/count={count}, SSAA={ssaa}", probe, seconds=150 if ssaa else 100)

    def tap(self, node):
        x0, y0, x1, y1 = rect(node)
        self.shell("input", "tap", str((x0 + x1) // 2), str((y0 + y1) // 2))

    def scroll(self, root, down):
        scrolls = [n for n in app_nodes(root) if n.get("class") == "android.widget.ScrollView"]
        require(scrolls, "Editor body ScrollView unavailable")
        x0, y0, x1, y1 = rect(scrolls[0])
        x = x1 - max(4, (x1 - x0) // 70)  # outer padding avoids PreviewView touch interception
        top, bottom = y0 + (y1 - y0) // 5, y1 - (y1 - y0) // 5
        a, b = (bottom, top) if down else (top, bottom)
        self.shell("input", "swipe", str(x), str(a), str(x), str(b), "350")
        time.sleep(.4)

    def click_text(self, title):
        # Search visible exact labels. Scroll vertically within the actual editor
        # body; no hardcoded screen tap coordinates or accessibility injection.
        for direction in (False, True):
            for _ in range(7):
                root = self.until("editor UI", self.xml, seconds=35)
                hits = [n for n in app_nodes(root) if n.get("text", "").casefold() == title.casefold()
                        and n.get("enabled") == "true" and visible_bounds(n)]
                if hits:
                    self.tap(hits[0])
                    return
                if not any(n.get("class") == "android.widget.ScrollView" for n in app_nodes(root)):
                    time.sleep(.5)
                    continue
                self.scroll(root, down=direction)
        raise SmokeError("Couldn't find enabled widget: " + title)

    def new_project(self):
        self.click_text("New project")
        root=self.until("project name dialog",self.xml,seconds=25)
        fields=[n for n in app_nodes(root) if n.get("class")=="android.widget.EditText" and n.get("enabled")=="true"]
        require(fields,"New project name entry missing")
        self.tap(fields[0]);self.shell("input", "text", "TriForge-CI")
        self.click_text("Continue")
        # Project creation completes on the native owner worker and opens Editor.
        # Avoid racing that navigation with the subsequent Home tap.
        def editor_ready():
            root = self.xml()
            if root is None:
                return None
            return any(n.get("text") == "+ Add" and n.get("enabled") == "true"
                       and visible_bounds(n) for n in app_nodes(root))
        self.until("new project editor ready", editor_ready, seconds=100)
        self.click_text("Home")
        self.click_text("New template")
        self.click_text("Neon studio")
        self.click_text("Continue")

    def open_editor(self):
        self.click_text("Editor")

    def create_cube(self):
        self.click_text("+ Add")
        self.click_text("+ Cube")

    def screenshot(self, name):
        # Return to the top so the actual rendered viewport is visible, not the
        # editor's lower scrolling form. Use the viewport accessibility label.
        # Modern editor keeps the viewport visible outside the panel ScrollViews.
        for _ in range(6):
            root = self.until("editor UI", self.xml, seconds=35)
            candidates = [n for n in app_nodes(root)
                          if n.get("content-desc", "").startswith("TriForge rendered scene")]
            if candidates:
                area = rect(candidates[0])
                # At the top, both viewport heading and preview are visible.
                if any(n.get("text") == "Viewport" for n in app_nodes(root)) and area[3] - area[1] >= 180:
                    raw = self.call("exec-out", "screencap", "-p", timeout=20)
                    signature = preview_signature(raw, area)
                    (self.directory / f"{name}.png").write_bytes(raw)
                    print(name, signature, flush=True)
                    return signature
            if any(n.get("class") == "android.widget.ScrollView" for n in app_nodes(root)):
                self.scroll(root, down=False)
            else:time.sleep(.4)
        raise SmokeError("Could not expose the scene viewport for screenshot")

    def diagnostics(self):
        if not self.verified_disposable:
            return
        if self.last_xml:
            (self.directory / "failure-ui.xml").write_bytes(self.last_xml)
        # One bounded best-effort capture. Never capture an unverified device.
        for name, args in (
            ("failure.png", ("exec-out", "screencap", "-p")),
            ("failure-logcat.txt", ("logcat", "-d", "-t", "300", "-v", "threadtime",
                                    "AndroidRuntime:E", "libc:F", "DEBUG:F", "*:S")),
        ):
            try:
                proc = subprocess.run([self.adb, "-s", self.serial, *args], stdout=subprocess.PIPE,
                                      stderr=subprocess.PIPE, timeout=15, check=False)
                if proc.returncode == 0:
                    (self.directory / name).write_bytes(proc.stdout)
            except (OSError, subprocess.TimeoutExpired):
                pass

    def cleanup(self):
        if self.verified_disposable:
            try:
                subprocess.run([self.adb, "-s", self.serial, "shell", "rm", "-f", self.remote_xml],
                               timeout=8, stdout=subprocess.DEVNULL, stderr=subprocess.DEVNULL, check=False)
            except (OSError, subprocess.TimeoutExpired):
                pass


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--apk", type=Path, default=Path("platform/android/app/build/outputs/apk/debug/app-debug.apk"))
    parser.add_argument("--serial", default=os.environ.get("ANDROID_SERIAL", "emulator-5554"))
    parser.add_argument("--output", type=Path, default=Path("artifacts/android-smoke"))
    parser.add_argument("--timeout", type=int, default=900)
    parser.add_argument("--disposable-emulator", action="store_true",
                        help="Confirms this is a fresh test AVD; clears TriForge app data")
    parser.add_argument("--require-gles", action="store_true", help="Require actual GLES diagnostics on a known capable emulator")
    parser.add_argument("--ultra", action="store_true", help="Also verify opt-in real 2x SSAA mobile Ultra")
    args = parser.parse_args()
    require(args.disposable_emulator, "Pass --disposable-emulator only for a throwaway AVD")
    require(60 <= args.timeout <= 1800, "--timeout must be in [60,1800]")
    require(args.apk.is_file() and args.apk.suffix == ".apk", "Build the TriForge debug APK first")
    adb = shutil.which("adb")
    require(adb is not None, "Install Android SDK platform-tools and put adb on PATH")
    directory = args.output.resolve()
    directory.mkdir(parents=True, exist_ok=True)
    emulator = Emulator(adb, args.serial, directory, args.timeout)
    try:
        emulator.boot()
        emulator.shell("wm", "dismiss-keyguard")
        emulator.install(args.apk.resolve())
        emulator.reset_test_app()
        emulator.launch()
        emulator.new_project()
        (count, _, _), baseline = emulator.wait_scene(first=True)
        require(count > 0, "Expected actual populated TriForge scene")
        backend_labels = [n.get("text", "") for n in app_nodes(emulator.xml())
                          if DETAILS.fullmatch(" ".join(n.get("text", "").split()))]
        require(backend_labels, "Missing renderer diagnostics")
        print("Initial renderer:", backend_labels[0], flush=True)
        if args.require_gles:
            require("OpenGL ES:" in backend_labels[0],
                    "Expected real GLES render on the SwiftShader emulator: " + backend_labels[0])
        initial = emulator.screenshot("01-initial")

        emulator.create_cube()
        _, created = emulator.wait_scene(count + 1)
        old_rows, new_rows = entity_rows(baseline), entity_rows(created)
        require(new_rows[:-1] == old_rows and ' "Cube" ' in new_rows[-1],
                "Create Cube did not append one real authored entity")
        created_image = emulator.screenshot("02-created")
        require(created_image["bounds"] == initial["bounds"] and
                created_image["sample_sha256"] != initial["sample_sha256"],
                "Viewport scene pixels did not change after Cube creation")

        emulator.click_text("Undo")
        _, undone = emulator.wait_scene(count)
        require(entity_rows(undone) == old_rows, "Undo did not restore original entity records")
        undone_image = emulator.screenshot("03-undone")
        require(undone_image["bounds"] == initial["bounds"] and
                undone_image["sample_sha256"] == initial["sample_sha256"],
                "Undo did not restore original rendered viewport pixels")

        emulator.create_cube()
        _, saved = emulator.wait_scene(count + 1)
        require(entity_rows(saved)[:-1] == old_rows, "Second Cube creation was not persisted")
        emulator.launch()  # force-stop + actual Activity relaunch
        emulator.open_editor()
        _, reopened = emulator.wait_scene(count + 1, first=True)
        require(reopened == saved, "Working project bytes changed across relaunch")

        # Same APK/signing key reinstall exercises Android's app update/data
        # retention path. This is intentionally NOT proof of a version upgrade.
        emulator.install(args.apk.resolve())
        emulator.launch()
        emulator.open_editor()
        _, reinstalled = emulator.wait_scene(count + 1, first=True)
        require(reinstalled == saved, "Working project bytes changed after same-APK reinstall")
        persisted = emulator.screenshot("04-persisted")
        report = {"result": "pass", "initial_entities": count, "persisted_entities": count + 1,
                  "project_sha256_after_relaunch_and_reinstall": hashlib.sha256(saved).hexdigest(),
                  "initial": initial, "renderer": backend_labels[0], "created": created_image, "undone": undone_image,
                  "persisted": persisted, "ultra": None}
        if args.ultra:
            emulator.click_text("Balanced")
            emulator.click_text("Ultra")
            (actual_count, elapsed, scale), after = emulator.wait_scene(count + 1, ssaa=2)
            require(after == saved and actual_count == count + 1,
                    "Quality change must not mutate authored project bytes")
            report["ultra"] = {"scale": scale, "render_ms": elapsed,
                               "screenshot": emulator.screenshot("05-ultra")}
        (directory / "report.json").write_text(json.dumps(report, indent=2) + "\n", encoding="utf-8")
        print("PASS Android MainActivity real render, create/undo, autosaved bytes across relaunch/reinstall"
              + (", Ultra real 2x SSAA" if args.ultra else ""), flush=True)
    except Exception:
        emulator.diagnostics()
        raise
    finally:
        emulator.cleanup()


if __name__ == "__main__":
    try:
        main()
    except (SmokeError, OSError, ValueError, UnicodeError, ET.ParseError, zlib.error) as error:
        print(f"Android smoke FAILED: {error}", file=sys.stderr)
        sys.exit(1)

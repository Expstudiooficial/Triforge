"""Host-side fixture tests only. These do not simulate/pass a device run."""
import struct
import unittest
import zlib
import xml.etree.ElementTree as ET
import android_emulator_smoke as smoke


def chunk(kind, data):
    return struct.pack(">I", len(data)) + kind + data + struct.pack(">I", zlib.crc32(kind + data))


def fixture_png(width, height, blank=False):
    channels = 4
    rows = bytearray()
    last = bytearray(width * channels)
    expected = bytearray()
    for y in range(height):
        row = bytearray()
        for x in range(width):
            row.extend((0, 0, 0, 255) if blank else (x % 256, y % 256, (x + y) % 256, 255))
        expected.extend(row)
        kind = y % 5
        rows.append(kind)
        for i, current in enumerate(row):
            a = row[i - channels] if i >= channels else 0
            b = last[i]
            c = last[i - channels] if i >= channels else 0
            p = a + b - c
            pa, pb, pc = abs(p - a), abs(p - b), abs(p - c)
            paeth = a if pa <= pb and pa <= pc else b if pb <= pc else c
            predictor = (0, a, b, (a + b) // 2, paeth)[kind]
            rows.append((current - predictor) & 255)
        last = row
    header = struct.pack(">IIBBBBB", width, height, 8, 6, 0, 0, 0)
    return smoke.PNG + chunk(b"IHDR", header) + chunk(b"IDAT", zlib.compress(rows)) + chunk(b"IEND", b""), expected


class HostTests(unittest.TestCase):
    def test_project_rows(self):
        rows = smoke.entity_rows(b'TFSCENE 4\nNEXT 2\nSELECTION 1\nENTITIES 1\nE 1 0 "Cube" 0\n')
        self.assertEqual(rows, ('E 1 0 "Cube" 0',))
        with self.assertRaises(smoke.SmokeError):
            smoke.entity_rows(b"TFSCENE 4\nNEXT 3\nSELECTION 0\nENTITIES 2\n")
        with self.assertRaises(smoke.SmokeError):
            smoke.entity_rows(b"run-as: package not debuggable")

    def test_details(self):
        tree = ET.fromstring('<hierarchy><node package="com.expstudio.triforge" text="Exp_studio · 17 entities · CPU 53.1 ms · 2× SSAA"/></hierarchy>')
        self.assertEqual(smoke.scene_details(tree), (17, 53.1, 2))
        tree[0].set("text", "16 entities · 512.3 ms · CPU fallback: GLSL shader compile failed:\nERROR")
        self.assertEqual(smoke.scene_details(tree), (16, 512.3, 1))
        tree[0].set("text", "16 entities · 10.1 ms · OpenGL ES: SwiftShader")
        self.assertEqual(smoke.scene_details(tree), (16, 10.1, 1))

    def test_png_filters_and_nonblank(self):
        image, expected = fixture_png(160, 160)
        w, h, channels, pixels = smoke.png_pixels(image)
        self.assertEqual((w, h, channels), (160, 160, 4))
        self.assertEqual(pixels, expected)
        sig = smoke.preview_signature(image, (0, 0, 160, 160))
        self.assertGreater(sig["sampled_colors"], 32)
        blank, _ = fixture_png(160, 160, blank=True)
        with self.assertRaises(smoke.SmokeError):
            smoke.preview_signature(blank, (0, 0, 160, 160))
        with self.assertRaises(smoke.SmokeError):
            smoke.preview_signature(image, (0, 0, 161, 160))
        with self.assertRaises(smoke.SmokeError):
            smoke.png_pixels(image[:-1])


if __name__ == "__main__":
    unittest.main()

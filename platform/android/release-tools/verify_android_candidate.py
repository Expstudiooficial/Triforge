#!/usr/bin/env python3
"""Fail-closed metadata/signature gate for a candidate TriForge Android APK.

Does not sign, install, upload or modify the APK. Not a substitute for device tests.
"""
from __future__ import annotations
import argparse
import hashlib
import json
from pathlib import Path
import re
import subprocess
import sys
import zipfile

PACKAGE = 'com.expstudio.triforge'
ABIS = frozenset({'arm64-v8a', 'x86_64'})
MAX_APK_BYTES = 256 * 1024 * 1024
MAX_OUTPUT = 2 * 1024 * 1024


def need(condition, message):
    if not condition:
        raise ValueError(message)


def version(text):
    need(isinstance(text, str) and re.fullmatch(r'(?:0|[1-9][0-9]{0,5})\.(?:0|[1-9][0-9]{0,5})\.(?:0|[1-9][0-9]{0,5})', text), 'Version must be numeric major.minor.patch')
    return tuple(map(int, text.split('.')))


def fingerprint(text):
    need(isinstance(text, str), 'A trusted signer SHA-256 fingerprint is required')
    if ':' in text:
        need(re.fullmatch(r'(?:[0-9a-fA-F]{2}:){31}[0-9a-fA-F]{2}', text), 'Invalid signer SHA-256 fingerprint')
    normalized = text.replace(':', '').lower()
    need(re.fullmatch(r'[0-9a-f]{64}', normalized), 'Invalid signer SHA-256 fingerprint')
    return normalized


def validate_signers(output, expected):
    # apksigner exit success is mandatory separately, and v2 coverage is required
    # for the current Android 26 baseline. Reject extra signers and duplicates.
    candidates = re.findall(r'^Signer #(\d+) certificate SHA-256 digest:\s*([0-9a-fA-F:]+)\s*$', output, re.M)
    need(len(candidates) == 1 and candidates[0][0] == '1', 'Expected exactly one APK signer certificate')
    need(fingerprint(candidates[0][1]) == fingerprint(expected), 'APK signer does not match the owner-pinned certificate')
    v2 = re.findall(r'^Verified using v2 scheme \(APK Signature Scheme v2\):\s*(true|false)\s*$', output, re.M)
    need(v2 == ['true'], 'APK must have a verified v2 signature for Android 26+')
    return fingerprint(expected)


def validate_badging(output, expected_version, code):
    lines = [line for line in output.splitlines() if line.startswith('package:')]
    need(len(lines) == 1, 'Expected exactly one package declaration from aapt2')
    pairs = re.findall(r"\b([\w]+)='([^']*)'", lines[0])
    need(len(pairs) == len(dict(pairs)), 'Duplicate package metadata')
    values = dict(pairs)
    need(values.get('name') == PACKAGE, 'Wrong application ID')
    need(values.get('versionCode') == str(code), 'Wrong APK version code')
    need(values.get('versionName') == expected_version, 'Wrong APK version name')
    need(re.findall(r"^(?:sdkVersion|minSdkVersion):\s*'(\d+)'\s*$", output, re.M) == ['26'], 'Unexpected minimum Android SDK')
    need(not re.search(r'^application-debuggable(?:\s|$)', output, re.M), 'Debuggable APK is not a production candidate')
    lines = [line for line in output.splitlines() if line.startswith('native-code:')]
    need(len(lines) == 1, 'Missing APK ABI declaration')
    abis = re.findall(r"'([^']+)'", lines[0])
    need(len(abis) == len(ABIS) and frozenset(abis) == ABIS, 'Unexpected APK native ABIs')


def validate_manifest_tree(output):
    # aapt2 xmltree prints Android boolean attributes as typed integers, or
    # literal true/false. An absent flag means false. Unknown output fails closed.
    need(re.search(r'^\s*E: manifest(?:\s|$)', output, re.M) and re.search(r'^\s*E: application(?:\s|$)', output, re.M), 'Unexpected Android manifest dump')
    for key in ('debuggable', 'testOnly'):
        attrs = re.findall(r'^\s*A:\s+(?:android|http://schemas\.android\.com/apk/res/android):' + key + r'(?:\([^\n]*?\))?\s*=(.*)$', output, re.M)
        need(len(attrs) <= 1, 'Duplicate Android ' + key + ' flag')
        if attrs:
            # AAPT2 can annotate literal boolean types. Only a clear false/zero is allowed.
            text = attrs[0].strip()
            need(bool(re.fullmatch(r'(?:\(type 0x12\)\s*)?(?:0x0+|0|false|"false")(?:\s*\(Raw: "false"\))?', text)), 'APK is debug/test-only or flag is ambiguous: ' + key)


def validate_zip(apk):
    with zipfile.ZipFile(apk) as z:
        names = z.namelist()
        need(len(names) <= 100000 and len(set(names)) == len(names), 'APK members invalid or duplicate')
        expected = {'AndroidManifest.xml', 'classes.dex'} | {f'lib/{abi}/libtriforge_android.so' for abi in ABIS}
        need(expected <= set(names), 'APK missing manifest, dex, or expected native libraries')


def sha256(path):
    h = hashlib.sha256()
    with path.open('rb') as f:
        for chunk in iter(lambda: f.read(1024 * 1024), b''):
            h.update(chunk)
    return h.hexdigest()


def run_tool(args):
    # Tool paths supplied by the release operator, no shell or credential inputs.
    p = subprocess.run(args, capture_output=True, timeout=60, check=False)
    need(p.returncode == 0, f'{Path(args[0]).name} failed verification (exit {p.returncode})')
    need(len(p.stdout) <= MAX_OUTPUT and len(p.stderr) <= MAX_OUTPUT, 'Unexpected SDK tool output size')
    return p.stdout.decode('utf-8', errors='strict')


def verify(apk, apksigner, aapt2, expected_cert, expected_version, code, previous_code=0, previous_version=None, runner=run_tool):
    version(expected_version)
    fingerprint(expected_cert)
    need(type(code) is int and type(previous_code) is int and 0 <= previous_code < code <= 2100000000, 'APK version code must strictly increase')
    need((previous_code == 0) == (previous_version is None), 'Provide previous version and code together, or code 0 for first release')
    if previous_version is not None:
        need(version(expected_version) > version(previous_version), 'Release version must strictly increase')
    apk = Path(apk)
    need(apk.is_file() and not apk.is_symlink() and 0 < apk.stat().st_size <= MAX_APK_BYTES, 'Expected a regular bounded APK file')
    start = sha256(apk)
    validate_zip(apk)
    cert = validate_signers(runner([str(apksigner), 'verify', '--verbose', '--print-certs', '--min-sdk-version', '26', str(apk)]), expected_cert)
    validate_badging(runner([str(aapt2), 'dump', 'badging', str(apk)]), expected_version, code)
    validate_manifest_tree(runner([str(aapt2), 'dump', 'xmltree', '--file', 'AndroidManifest.xml', str(apk)]))
    need(sha256(apk) == start, 'APK bytes changed during verification')
    return {'package': PACKAGE, 'version': expected_version, 'version_code': code, 'abis': sorted(ABIS), 'sha256': start, 'certificate_sha256': cert, 'qualification': 'signature-and-metadata-only'}


def main():
    p = argparse.ArgumentParser(description=__doc__)
    p.add_argument('--apk', type=Path, required=True)
    p.add_argument('--apksigner', type=Path, required=True)
    p.add_argument('--aapt2', type=Path, required=True)
    p.add_argument('--certificate-sha256', required=True, help='Owner-pinned public certificate fingerprint; not a private key')
    p.add_argument('--version', required=True)
    p.add_argument('--version-code', type=int, required=True)
    p.add_argument('--previous-version-code', type=int, required=True, help='0 only for the first production release')
    p.add_argument('--previous-version')
    a = p.parse_args()
    try:
        result = verify(a.apk, a.apksigner, a.aapt2, a.certificate_sha256, a.version, a.version_code, a.previous_version_code, a.previous_version)
    except (ValueError, OSError, zipfile.BadZipFile, subprocess.TimeoutExpired, UnicodeError) as e:
        print(f'Rejected: {e}', file=sys.stderr)
        return 1
    print(json.dumps(result, indent=2, sort_keys=True))
    return 0


if __name__ == '__main__':
    raise SystemExit(main())

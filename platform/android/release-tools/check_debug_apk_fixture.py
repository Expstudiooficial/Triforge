"""Exercise SDK output parsing against CI's actual debug APK; never authorize release."""
import argparse
import re
from pathlib import Path
from verify_android_candidate import run_tool, validate_signers, validate_badging, validate_manifest_tree, validate_zip

p=argparse.ArgumentParser(description=__doc__)
p.add_argument('--apk',type=Path,required=True)
p.add_argument('--apksigner',type=Path,required=True)
p.add_argument('--aapt2',type=Path,required=True)
a=p.parse_args()
validate_zip(a.apk)
signed=run_tool([str(a.apksigner),'verify','--verbose','--print-certs','--min-sdk-version','26',str(a.apk)])
cert=re.findall(r'^Signer #1 certificate SHA-256 digest:\s*([0-9a-fA-F:]+)\s*$',signed,re.M)
assert len(cert)==1, 'Expected one CI debug signer'
# The self-derived debug fingerprint is for parser fixtures, NEVER a release trust pin.
validate_signers(signed,cert[0])
badging=run_tool([str(a.aapt2),'dump','badging',str(a.apk)])
try:
    validate_badging(badging,'0.9.0-dev',1)
except ValueError as e:
    assert 'Debuggable APK' in str(e), f'Unexpected debug metadata result: {e}'
else:
    raise SystemExit('Debug APK was accepted by metadata gate')
manifest=run_tool([str(a.aapt2),'dump','xmltree','--file','AndroidManifest.xml',str(a.apk)])
try:
    validate_manifest_tree(manifest)
except ValueError as e:
    assert 'debuggable' in str(e), f'Unexpected debug manifest result: {e}'
else:
    raise SystemExit('Debug manifest was accepted')
print('PASS real SDK signature parsing and mandatory rejection of CI debug APK. No release certification.')

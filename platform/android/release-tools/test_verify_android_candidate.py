import hashlib
from pathlib import Path
import tempfile
import unittest
import zipfile
from verify_android_candidate import verify, validate_signers, validate_badging, validate_manifest_tree, fingerprint

CERT = 'a1' * 32
SIGN = f'Verifies\nVerified using v2 scheme (APK Signature Scheme v2): true\nSigner #1 certificate SHA-256 digest: {CERT}\n'
BADGE = "package: name='com.expstudio.triforge' versionCode='15' versionName='0.9.1'\nsdkVersion:'26'\nnative-code: 'arm64-v8a' 'x86_64'\n"
TREE = 'E: manifest (line=1)\n  E: application (line=2)\n    A: android:debuggable(0x0101000f)=(type 0x12)0x0\n'

class CandidateTests(unittest.TestCase):
    def setUp(self):
        self.temp = tempfile.TemporaryDirectory()
        self.apk = Path(self.temp.name) / 'candidate.apk'
        self.write_zip()
        self.calls = []
    def tearDown(self): self.temp.cleanup()
    def write_zip(self, missing=None):
        with zipfile.ZipFile(self.apk, 'w') as z:
            for n in ('AndroidManifest.xml','classes.dex','lib/arm64-v8a/libtriforge_android.so','lib/x86_64/libtriforge_android.so'):
                if n != missing: z.writestr(n,b'fixture')
    def fake(self, args):
        self.calls.append(args)
        return {'apksigner': SIGN, 'badging': BADGE, 'xmltree': TREE}[args[0] if args[0]=='apksigner' else args[2]]
    def verify(self, **kw):
        return verify(self.apk,'apksigner','aapt2',CERT,'0.9.1',15,14,'0.9.0',runner=self.fake,**kw)
    def test_candidate(self):
        r=self.verify(); self.assertEqual(len(self.calls),3)
        self.assertEqual(r['sha256'],hashlib.sha256(self.apk.read_bytes()).hexdigest())
        self.assertEqual(r['qualification'],'signature-and-metadata-only')
    def test_wrong_cert_and_multiple_signers(self):
        for data in (SIGN.replace(CERT,'f0'*32), SIGN + 'Signer #2 certificate SHA-256 digest: '+CERT+'\n', SIGN.replace('true','false')):
            with self.assertRaises(ValueError): validate_signers(data,CERT)
        self.assertEqual(fingerprint(':'.join(['A1']*32)),CERT)
    def test_current_aapt2_min_sdk_label(self):
        validate_badging(BADGE.replace("sdkVersion:","minSdkVersion:"),"0.9.1",15)
        with self.assertRaises(ValueError):validate_badging(BADGE+"minSdkVersion:'26'\n","0.9.1",15)
    def test_debug_test_and_metadata(self):
        for text in (BADGE+'application-debuggable\n',BADGE.replace('15','14'),BADGE.replace('com.expstudio.triforge','com.other.app'),BADGE.replace("'x86_64'",''),BADGE.replace("sdkVersion:'26'","sdkVersion:'24'")):
            with self.assertRaises(ValueError): validate_badging(text,'0.9.1',15)
        for tree in (TREE.replace('0x0\n','0xffffffff\n'), TREE+'    A: android:testOnly(0x01010272)=(type 0x12)0xffffffff\n', TREE.replace('0x0\n','unknown\n'), 'unrecognized'):
            with self.assertRaises(ValueError): validate_manifest_tree(tree)
    def test_current_xmltree_namespace_uri(self):
        uri= TREE.replace('android:','http://schemas.android.com/apk/res/android:').replace('(type 0x12)0x0','false')
        validate_manifest_tree(uri)
        with self.assertRaises(ValueError):validate_manifest_tree(uri.replace('false','true'))
        with self.assertRaises(ValueError):validate_manifest_tree(uri+'    A: http://schemas.android.com/apk/res/android:testOnly(0x01010272)=true\n')
    def test_version_gate_before_tools(self):
        for code,prev,old in ((15,15,'0.9.0'),(15,14,'0.9.1'),(15,14,None),(15,0,'0.9.0')):
            with self.assertRaises(ValueError):verify(self.apk,'apksigner','aapt2',CERT,'0.9.1',code,prev,old,runner=self.fake)
        self.assertEqual(self.calls,[])
    def test_missing_abi_and_mutation(self):
        self.write_zip('lib/x86_64/libtriforge_android.so')
        with self.assertRaises(ValueError):self.verify()
        self.assertEqual(self.calls,[])
        self.write_zip()
        def change(args):
            value=self.fake(args)
            if 'xmltree' in args:
                with self.apk.open('ab') as out:out.write(b'changed')
            return value
        with self.assertRaises(ValueError):verify(self.apk,'apksigner','aapt2',CERT,'0.9.1',15,14,'0.9.0',runner=change)
    def test_tool_error_fail_closed(self):
        def failure(args):raise ValueError('SDK failed')
        with self.assertRaises(ValueError):verify(self.apk,'apksigner','aapt2',CERT,'0.9.1',15,14,'0.9.0',runner=failure)

if __name__=='__main__':unittest.main()

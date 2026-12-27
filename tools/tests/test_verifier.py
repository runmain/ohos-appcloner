"""Independent v2 verifier regression tests, using isolated desktop test keys."""
import importlib.util
import hashlib
import os
from pathlib import Path
import struct
import subprocess
import tempfile
import unittest
import zipfile

ROOT = Path(__file__).resolve().parents[2]
SPEC = importlib.util.spec_from_file_location('artifact_verifier', ROOT / 'tools/verify_apk_artifact.py')
VERIFIER = importlib.util.module_from_spec(SPEC)
SPEC.loader.exec_module(VERIFIER)


class IndependentVerifierTests(unittest.TestCase):
    @classmethod
    def setUpClass(cls):
        cls.directory = tempfile.TemporaryDirectory(prefix='dock-v2-test-', dir=ROOT / '.build')
        cls.path = Path(cls.directory.name)
        cls.source = ROOT / '.build/fixture/fixture.apk'
        cls.original = cls.path / 'verified.apk'
        cli = os.environ.get('DOCK_CLI', str(ROOT / '.build/native_cli'))
        result = subprocess.run([cli, str(cls.source), str(cls.original), '100',
                                 str(ROOT / 'entry/src/main/resources/rawfile/runtime_helper.dex'),
                                 str(cls.path / 'certificate.der')], capture_output=True, text=True)
        if result.returncode:
            raise RuntimeError(result.stderr)
        cls.bytes = cls.original.read_bytes()
        with zipfile.ZipFile(cls.original) as archive:
            cls.directory_offset = archive.start_dir
        cls.block_start = cls.directory_offset - struct.unpack_from('<Q', cls.bytes, cls.directory_offset - 24)[0] - 8

    @classmethod
    def tearDownClass(cls):
        cls.directory.cleanup()

    def write_mutation(self, name, data):
        target = self.path / name
        target.write_bytes(data)
        return target

    @staticmethod
    def lp(data, offset):
        length = struct.unpack_from('<I', data, offset)[0]
        return offset + 4, offset + 4 + length

    def test_valid_signature_and_all_protected_entries(self):
        with zipfile.ZipFile(self.source) as source:
            expected_manifest = source.read('AndroidManifest.xml')
        report = VERIFIER.verify(self.source, self.original, 100)
        self.assertTrue(report['v2Verified'])
        self.assertTrue(report['manifestVerified'])
        self.assertEqual(report['manifestBytes'], len(expected_manifest))
        self.assertEqual(report['manifestSha256'], hashlib.sha256(expected_manifest).hexdigest())
        self.assertEqual(report['trackedEntryCount'], report['protectedEntryCount'])
        self.assertEqual(report['protectedEntryCount'], 6)
        self.assertEqual(len(report['protectedContentSha256']), 64)
        self.assertEqual(report['injectedApplicationCount'], 1)
        self.assertEqual(report['injectedOnResumeCount'], 0)
        self.assertEqual(report['helperDexMode'], 'merged_primary')

    def test_skip_native_mode_preserves_source_libraries_and_verifier_rejects_omission(self):
        output = self.path / 'skip-native.apk'
        result = subprocess.run([os.environ.get('DOCK_CLI', str(ROOT / '.build/native_cli')),
                                 str(self.source), str(output), '100',
                                 str(ROOT / 'entry/src/main/resources/rawfile/runtime_helper.dex'),
                                 str(self.path / 'certificate.der'), str(self.path / 'work'), '1'],
                                capture_output=True, text=True)
        self.assertEqual(result.returncode, 0, result.stderr)
        report = VERIFIER.verify(self.source, output, 100, skip_native_libraries=True)
        self.assertEqual(report['nativeLibrariesPreserved'], 1)
        missing = self.path / 'missing-native.apk'
        with zipfile.ZipFile(output) as src, zipfile.ZipFile(missing, 'w') as dst:
            for item in src.infolist():
                if item.filename != 'lib/arm64-v8a/libfixture.so':
                    dst.writestr(item.filename, src.read(item), compress_type=item.compress_type)
        for mode in (False, True):
            with self.subTest(skip=mode, case='missing'):
                with self.assertRaisesRegex(ValueError, 'native library set mismatch'):
                    VERIFIER.verify(self.source, missing, 100, skip_native_libraries=mode)
        # Keep the signed APK intact and vary the comparison baseline.
        lib = 'lib/arm64-v8a/libfixture.so'
        for case in ('extra', 'abi', 'content', 'length'):
            reference = self.path / (case + '.apk')
            with zipfile.ZipFile(self.source) as src, zipfile.ZipFile(reference, 'w') as dst:
                for item in src.infolist():
                    name, data = item.filename, src.read(item)
                    if name == lib:
                        if case == 'extra':
                            continue
                        if case == 'abi':
                            name = 'lib/x86/libfixture.so'
                        if case == 'content':
                            data = bytes([data[0] ^ 1]) + data[1:]
                        if case == 'length':
                            data += b'x'
                    dst.writestr(name, data, compress_type=item.compress_type)
            error = 'native library set mismatch' if case in ('extra', 'abi') else 'entry content changed'
            for mode in (False, True):
                with self.subTest(skip=mode, case=case), self.assertRaisesRegex(ValueError, error):
                    VERIFIER.verify(reference, output, 100, skip_native_libraries=mode)

    def test_signed_output_against_changed_reference(self):
        # Keep the signed candidate intact; change only the comparison baseline.
        for entry in ('AndroidManifest.xml', 'assets/protected.bin', 'lib/arm64-v8a/libfixture.so',
                      'res/raw/protected.bin', 'META-INF/services/preserved'):
            with self.subTest(entry=entry):
                changed = self.path / 'changed-reference.apk'
                with zipfile.ZipFile(self.source) as src, zipfile.ZipFile(changed, 'w') as dst:
                    for info in src.infolist():
                        data = bytearray(src.read(info))
                        if info.filename == entry:
                            if entry == 'AndroidManifest.xml':
                                marker = 'android.permission.INTERNET'
                                pos = max(data.find(marker.encode(enc)) for enc in ('utf8', 'utf-16le'))
                                self.assertGreaterEqual(pos, 0)
                                data[pos] ^= 1
                            else:
                                data[len(data) // 2] ^= 1
                        dst.writestr(info.filename, data, compress_type=info.compress_type)
                with self.assertRaisesRegex(ValueError, 'entry content changed: ' + entry):
                    VERIFIER.verify(changed, self.original, 100)

    def test_protected_set_differences(self):
        for missing in [True, False]:
            with self.subTest(missing=missing):
                baseline = self.path / 'changed-set.apk'
                with zipfile.ZipFile(self.source) as src, zipfile.ZipFile(baseline, 'w') as dst:
                    for item in src.infolist():
                        if not missing or item.filename != 'assets/protected.bin':
                            dst.writestr(item.filename, src.read(item), compress_type=item.compress_type)
                    if not missing:
                        dst.writestr('assets/extra.bin', b'new')
                with self.assertRaisesRegex(ValueError, 'unexpected added ZIP entry|missing entries'):
                    VERIFIER.verify(baseline, self.original, 100)

    def test_wrong_injected_ratio_is_rejected(self):
        with self.assertRaisesRegex(ValueError, 'ratio constant mismatch'):
            VERIFIER.verify(self.source, self.original, 0)

    def test_local_header_change_is_rejected_by_chunk_digest(self):
        data = bytearray(self.bytes)
        self.assertEqual(data[:4], b'PK\x03\x04')
        data[10] ^= 1  # DOS time: payloads, CRCs, AXML and DEX remain unchanged.
        target = self.write_mutation('header-tampered.apk', data)
        with self.assertRaisesRegex(ValueError, 'APK content digest mismatch'):
            VERIFIER.verify(self.source, target, 100)

    def test_v2_signature_change_is_rejected_by_rsa(self):
        data = bytearray(self.bytes)
        pair = self.block_start + 8
        self.assertEqual(struct.unpack_from('<I', data, pair + 8)[0], 0x7109871a)
        signers, _ = self.lp(data, pair + 12)
        signer, _ = self.lp(data, signers)
        _, signed_data_end = self.lp(data, signer)
        signatures, _ = self.lp(data, signed_data_end)
        record, _ = self.lp(data, signatures)
        signature, end = self.lp(data, record + 4)
        self.assertEqual(end - signature, 256)
        data[signature + 128] ^= 1
        target = self.write_mutation('signature-tampered.apk', data)
        with self.assertRaisesRegex(ValueError, 'RSA PKCS#1 v1.5 SHA-256 signature mismatch'):
            VERIFIER.verify(self.source, target, 100)

    def test_signing_block_header_mismatch_is_rejected(self):
        data = bytearray(self.bytes)
        data[self.block_start] ^= 1
        target = self.write_mutation('block-size-tampered.apk', data)
        with self.assertRaisesRegex(ValueError, 'signing block size headers differ'):
            VERIFIER.verify(self.source, target, 100)

    def test_nonzero_alignment_padding_is_rejected(self):
        data = bytearray(self.bytes)
        pair = self.block_start + 8
        first_size = struct.unpack_from('<Q', data, pair)[0]
        pair += 8 + first_size
        self.assertEqual(struct.unpack_from('<I', data, pair + 8)[0], 0x42726577)
        self.assertGreater(struct.unpack_from('<Q', data, pair)[0], 4)
        data[pair + 12] = 1
        target = self.write_mutation('padding-tampered.apk', data)
        with self.assertRaisesRegex(ValueError, 'non-zero signing block padding'):
            VERIFIER.verify(self.source, target, 100)


if __name__ == '__main__':
    unittest.main()

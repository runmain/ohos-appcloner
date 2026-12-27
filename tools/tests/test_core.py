"""Phase 1 target contracts. All inputs and keys are isolated test artifacts."""
import json
import os
import copy
import hashlib
from pathlib import Path
import struct
import subprocess
import tempfile
import unittest
import zipfile
import zlib
import xml.etree.ElementTree as ET

ROOT = Path(__file__).resolve().parents[2]
CLI = Path(os.environ.get('DOCK_CLI', ROOT / '.build/native_cli'))
FIXTURE = ROOT / '.build/fixture/fixture.apk'
FIXTURE_FALLBACK = ROOT / '.build/fixture/fixture-fallback.apk'
HELPER = ROOT / 'entry/src/main/resources/rawfile/runtime_helper.dex'
BAIDU = Path('/Users/runmain/Downloads/BaiduMapForAuto_AndroidPhone_x640001.apk')


class CoreContractTests(unittest.TestCase):
    def setUp(self):
        self.tmp = tempfile.TemporaryDirectory(prefix='dock-test-', dir=ROOT / '.build')
        self.path = Path(self.tmp.name)

    def tearDown(self):
        self.tmp.cleanup()

    def run_engine(self, source, ratio=100, output=None, skip_native=False):
        command = [str(CLI), str(source), str(output or self.path / 'result.apk'),
                   str(ratio), str(HELPER), str(self.path / 'identity.der'),
                   str(self.path / 'work')]
        if skip_native:
            command.append('1')
        return subprocess.run(command,
                              capture_output=True, text=True)

    def test_skip_native_libraries_preserves_all_so_entries_and_reports_count(self):
        result = self.run_engine(FIXTURE, skip_native=True)
        self.assertEqual(result.returncode, 0, result.stderr)
        report = json.loads(result.stdout)
        self.assertTrue(report['skipNativeLibraries'])
        self.assertEqual(report['nativeLibrariesPreserved'], 1)
        output = self.path / 'result.apk'
        with zipfile.ZipFile(FIXTURE) as source, zipfile.ZipFile(output) as generated:
            source_native = {item.filename for item in source.infolist()
                             if item.filename.startswith('lib/') and item.filename.endswith('.so')}
            output_native = {item.filename for item in generated.infolist()
                             if item.filename.startswith('lib/') and item.filename.endswith('.so')}
            self.assertEqual(output_native, source_native)
            for name in source_native:
                self.assertEqual(generated.read(name), source.read(name), name)

    def test_native_libraries_multiple_abis_and_empty_set(self):
        for count in (0, 2):
            original = self.path / ('input-%d.apk' % count)
            with zipfile.ZipFile(FIXTURE) as src, zipfile.ZipFile(original, 'w') as dst:
                for item in src.infolist():
                    if not item.filename.endswith('.so'):
                        dst.writestr(copy.copy(item), src.read(item))
                if count:
                    dst.writestr('lib/arm64-v8a/libsame.so', b'arm64' * 256, zipfile.ZIP_STORED)
                    dst.writestr('lib/x86/libsame.so', b'x86' * 512, zipfile.ZIP_DEFLATED)
            for mode in (False, True):
                with self.subTest(count=count, skip=mode):
                    output = self.path / ('result-%d-%d.apk' % (count, mode))
                    result = self.run_engine(original, output=output, skip_native=mode)
                    self.assertEqual(result.returncode, 0, result.stderr)
                    report = json.loads(result.stdout)
                    self.assertEqual(report['nativeLibrariesPreserved'], count)
                    self.assertEqual(report['skipNativeLibraries'], mode)
                    with zipfile.ZipFile(original) as src, zipfile.ZipFile(output) as dst:
                        libs = lambda archive: {n: archive.read(n) for n in archive.namelist()
                                                if n.startswith('lib/') and n.endswith('.so')}
                        self.assertEqual(libs(src), libs(dst))

    def test_skip_native_libraries_preserves_non_native_protected_entries(self):
        result = self.run_engine(FIXTURE, skip_native=True)
        self.assertEqual(result.returncode, 0, result.stderr)
        with zipfile.ZipFile(FIXTURE) as source, zipfile.ZipFile(self.path / 'result.apk') as generated:
            for item in source.infolist():
                if item.filename.startswith('lib/') and item.filename.endswith('.so'):
                    continue
                if item.filename.startswith('classes') and item.filename.endswith('.dex'):
                    continue
                if item.filename in ('META-INF/OLD.SF', 'META-INF/OLD.RSA', 'META-INF/MANIFEST.MF'):
                    continue
                self.assertIn(item.filename, generated.namelist())
                self.assertEqual(source.read(item), generated.read(item.filename), item.filename)

    def test_native_libraries_remain_when_skip_option_is_off(self):
        result = self.run_engine(FIXTURE)
        self.assertEqual(result.returncode, 0, result.stderr)
        report = json.loads(result.stdout)
        self.assertFalse(report['skipNativeLibraries'])
        self.assertEqual(report['nativeLibrariesPreserved'], 1)
        with zipfile.ZipFile(FIXTURE) as source, zipfile.ZipFile(self.path / 'result.apk') as generated:
            self.assertEqual(generated.read('lib/arm64-v8a/libfixture.so'),
                             source.read('lib/arm64-v8a/libfixture.so'))

    def rewrite_fixture(self, name, replacements=None, additional=None, source_path=FIXTURE):
        result = self.path / name
        with zipfile.ZipFile(source_path) as source, zipfile.ZipFile(result, 'w') as output:
            for item in source.infolist():
                data = (replacements or {}).get(item.filename, source.read(item))
                output.writestr(copy.copy(item), data)
            for entry, data in (additional or {}).items():
                output.writestr(entry, data)
        return result

    @staticmethod
    def repair_dex_integrity(data):
        data[12:32] = hashlib.sha1(data[32:]).digest()
        struct.pack_into('<I', data, 8, zlib.adler32(data[12:]) & 0xffffffff)
        return bytes(data)

    @staticmethod
    def read_uleb(data, position):
        value, shift = 0, 0
        while True:
            byte = data[position]
            position += 1
            value |= (byte & 0x7f) << shift
            if not byte & 0x80:
                return value, position
            shift += 7

    def assert_closed_failure(self, result, text):
        self.assertNotEqual(result.returncode, 0)
        self.assertIn(text, result.stderr.lower())
        self.assertFalse((self.path / 'result.apk').exists())

    def test_permission_fixture_manifest_declares_supported_capabilities(self):
        android = '{http://schemas.android.com/apk/res/android}'
        root = ET.parse(ROOT / 'tools/fixtures/AndroidManifest.xml').getroot()
        permissions = {item.attrib.get(android + 'name') for item in root.findall('uses-permission')}
        self.assertTrue({
            'android.permission.INTERNET',
            'android.permission.ACCESS_COARSE_LOCATION',
            'android.permission.ACCESS_FINE_LOCATION',
            'android.permission.SYSTEM_ALERT_WINDOW',
            'android.permission.CAMERA',
            'android.permission.RECORD_AUDIO',
            'android.permission.FOREGROUND_SERVICE',
            'android.permission.POST_NOTIFICATIONS',
        } <= permissions)
        activity = root.find('./application/activity')
        self.assertIsNotNone(activity)
        self.assertEqual(activity.attrib.get(android + 'supportsPictureInPicture'), 'true')

    def test_duplicate_cross_dex_class_is_rejected(self):
        with zipfile.ZipFile(FIXTURE) as source:
            dex = source.read('classes.dex')
        apk = self.rewrite_fixture('duplicate-class.apk', additional={'classes2.dex': dex})
        self.assert_closed_failure(self.run_engine(apk), 'duplicate cross-dex class')

    def test_already_aligned_library_keeps_explicit_alignment_extra(self):
        source = self.path / 'already-aligned-library.apk'
        library = 'lib/arm64-v8a/libfixture.so'
        prefix = 'prefix.bin'
        prefix_size = 16384 - (30 + len(library)) - (30 + len(prefix))
        with zipfile.ZipFile(FIXTURE) as original, zipfile.ZipFile(source, 'w') as output:
            output.writestr(prefix, b'P' * prefix_size, compress_type=zipfile.ZIP_DEFLATED)
            output.writestr(library, original.read(library), compress_type=zipfile.ZIP_STORED)
            for item in original.infolist():
                if item.filename != library:
                    output.writestr(copy.copy(item), original.read(item))
        result = self.run_engine(source)
        self.assertEqual(result.returncode, 0, result.stderr)
        with zipfile.ZipFile(self.path / 'result.apk') as generated:
            item = generated.getinfo(library)
            self.assertEqual(item.compress_type, zipfile.ZIP_STORED)
            self.assertGreaterEqual(len(item.extra), 6)
            self.assertEqual(struct.unpack_from('<H', item.extra)[0], 0xd935)
            self.assertEqual((item.header_offset + 30 + len(library) + len(item.extra)) % 16384, 0)

    def test_stored_non_so_entries_are_4byte_aligned_and_so_is_16kb_aligned(self):
        result = self.run_engine(FIXTURE)
        self.assertEqual(result.returncode, 0, result.stderr)
        output = self.path / 'result.apk'
        with zipfile.ZipFile(output) as generated, output.open('rb') as raw:
            for item in generated.infolist():
                if item.is_dir() or item.compress_type != zipfile.ZIP_STORED:
                    continue
                align = 16384 if item.filename.startswith('lib/') and item.filename.endswith('.so') else 4
                raw.seek(item.header_offset + 26)
                name_len, extra_len = struct.unpack('<HH', raw.read(4))
                data_offset = item.header_offset + 30 + name_len + extra_len
                self.assertEqual(data_offset % align, 0, f'{item.filename} not {align}-byte aligned')
                self.assertGreaterEqual(extra_len, 6, f'{item.filename} missing 0xd935 extra')
                raw.seek(item.header_offset + 30 + name_len)
                self.assertEqual(struct.unpack('<H', raw.read(2))[0], 0xd935)

    def test_deflated_so_is_preserved_when_extract_native_libs_is_true(self):
        # Build a fixture manifest with extractNativeLibs=true (patching the literal boolean in AXML).
        with zipfile.ZipFile(FIXTURE) as original:
            manifest = bytearray(original.read('AndroidManifest.xml'))
            # Locate resource ID 0x010104ea in AXML resource map and flip its attribute value 0 -> 0xffffffff.
            res_map_idx = manifest.find(struct.pack('<I', 0x010104ea))
            self.assertNotEqual(res_map_idx, -1)
            # In fixture manifest, extractNativeLibs=false is encoded as type=0x12, data=0.
            # Find the unique attribute pattern: res=0x12 (valueType) followed by 0x00000000 after name idx.
            patched_manifest = False
            # Parse chunks to locate application's extractNativeLibs attribute cleanly.
            p = 8
            res_ids = []
            while p < len(manifest):
                ctype, hs, csize = struct.unpack_from('<HHI', manifest, p)
                if ctype == 0x180:
                    res_ids = list(struct.unpack_from('<' + 'I' * ((csize - 8) // 4), manifest, p + 8))
                elif ctype == 0x102:
                    start, item_size, count = struct.unpack_from('<HHH', manifest, p + 24)
                    for k in range(count):
                        a = p + 16 + start + k * item_size
                        name_idx = struct.unpack_from('<I', manifest, a + 4)[0]
                        if name_idx < len(res_ids) and res_ids[name_idx] == 0x010104ea:
                            struct.pack_into('<I', manifest, a + 16, 0xffffffff)
                            patched_manifest = True
                p += csize
            self.assertTrue(patched_manifest)
        source = self.path / 'extract-true-deflated-so.apk'
        with zipfile.ZipFile(FIXTURE) as original, zipfile.ZipFile(source, 'w') as out:
            for item in original.infolist():
                data = bytes(manifest) if item.filename == 'AndroidManifest.xml' else original.read(item)
                zi = copy.copy(item)
                if item.filename == 'lib/arm64-v8a/libfixture.so':
                    zi.compress_type = zipfile.ZIP_DEFLATED
                out.writestr(zi, data)
        result = self.run_engine(source)
        self.assertEqual(result.returncode, 0, result.stderr)
        with zipfile.ZipFile(self.path / 'result.apk') as generated, zipfile.ZipFile(source) as orig:
            so = generated.getinfo('lib/arm64-v8a/libfixture.so')
            self.assertEqual(so.compress_type, zipfile.ZIP_DEFLATED)
            self.assertEqual(generated.read(so.filename), orig.read(so.filename))
            self.assertEqual(generated.getinfo('resources.arsc').compress_type, zipfile.ZIP_STORED)

    def test_deflated_so_converted_to_stored_16kb_when_extract_native_libs_is_false(self):
        source = self.path / 'extract-false-deflated-so.apk'
        with zipfile.ZipFile(FIXTURE) as original, zipfile.ZipFile(source, 'w') as out:
            for item in original.infolist():
                zi = copy.copy(item)
                if item.filename == 'lib/arm64-v8a/libfixture.so':
                    zi.compress_type = zipfile.ZIP_DEFLATED
                out.writestr(zi, original.read(item))
        result = self.run_engine(source)
        self.assertEqual(result.returncode, 0, result.stderr)
        output = self.path / 'result.apk'
        with zipfile.ZipFile(output) as generated, zipfile.ZipFile(source) as orig, output.open('rb') as raw:
            so = generated.getinfo('lib/arm64-v8a/libfixture.so')
            self.assertEqual(so.compress_type, zipfile.ZIP_STORED)
            self.assertEqual(generated.read(so.filename), orig.read(so.filename))
            raw.seek(so.header_offset + 26)
            name_len, extra_len = struct.unpack('<HH', raw.read(4))
            self.assertEqual((so.header_offset + 30 + name_len + extra_len) % 16384, 0)

    def test_inheritance_cycle_is_rejected(self):
        with zipfile.ZipFile(FIXTURE) as source:
            dex = bytearray(source.read('classes.dex'))
        class_defs = struct.unpack_from('<I', dex, 100)[0]
        class_index = struct.unpack_from('<I', dex, class_defs)[0]
        struct.pack_into('<I', dex, class_defs + 8, class_index)
        apk = self.rewrite_fixture('cycle.apk', {'classes.dex': self.repair_dex_integrity(dex)})
        self.assert_closed_failure(self.run_engine(apk), 'inheritance cycle')

    def test_already_patched_input_is_rejected(self):
        first = self.path / 'first.apk'
        result = self.run_engine(FIXTURE, output=first)
        self.assertEqual(result.returncode, 0, result.stderr)
        before = first.read_bytes()
        self.assert_closed_failure(self.run_engine(first), 'already-patched')
        self.assertEqual(first.read_bytes(), before)

    def test_encrypted_zip_flag_is_rejected(self):
        data = bytearray(FIXTURE.read_bytes())
        eocd = data.rfind(b'PK\x05\x06')
        directory = struct.unpack_from('<I', data, eocd + 16)[0]
        flags = struct.unpack_from('<H', data, directory + 8)[0]
        struct.pack_into('<H', data, directory + 8, flags | 1)
        source = self.path / 'encrypted.apk'
        source.write_bytes(data)
        self.assert_closed_failure(self.run_engine(source), 'encrypted')

    def test_corrupt_axml_is_rejected(self):
        with zipfile.ZipFile(FIXTURE) as source:
            manifest = bytearray(source.read('AndroidManifest.xml'))
        manifest[0:2] = b'\0\0'
        apk = self.rewrite_fixture('bad-manifest.apk', {'AndroidManifest.xml': manifest})
        self.assert_closed_failure(self.run_engine(apk), 'axml')

    def test_final_on_resume_is_rejected(self):
        with zipfile.ZipFile(FIXTURE_FALLBACK) as source:
            dex = bytearray(source.read('classes.dex'))
        count, offset = struct.unpack_from('<II', dex, 56)
        strings = []
        for i in range(count):
            position = struct.unpack_from('<I', dex, offset + 4 * i)[0]
            _, position = self.read_uleb(dex, position)
            strings.append(bytes(dex[position:dex.index(0, position)]).decode('utf8'))
        class_count, classes = struct.unpack_from('<II', dex, 96)
        methods = struct.unpack_from('<I', dex, 92)[0]
        changed = False
        for i in range(class_count):
            position = struct.unpack_from('<I', dex, classes + 32 * i + 24)[0]
            if not position:
                continue
            counts = []
            for _ in range(4):
                value, position = self.read_uleb(dex, position)
                counts.append(value)
            for n in counts[:2]:
                for _ in range(n):
                    _, position = self.read_uleb(dex, position)
                    _, position = self.read_uleb(dex, position)
            for n in counts[2:]:
                index = 0
                for _ in range(n):
                    difference, position = self.read_uleb(dex, position)
                    index += difference
                    flags_at = position
                    flags, position = self.read_uleb(dex, position)
                    code, position = self.read_uleb(dex, position)
                    name = struct.unpack_from('<I', dex, methods + 8 * index + 4)[0]
                    if strings[name] == 'onResume' and code:
                        self.assertLess(flags | 0x10, 128)
                        self.assertEqual(flags_at + 1, position - len(self.encode_uleb(code)))
                        dex[flags_at] = flags | 0x10
                        changed = True
        self.assertTrue(changed)
        apk = self.rewrite_fixture('final-method.apk', {'classes.dex': self.repair_dex_integrity(dex)}, source_path=FIXTURE_FALLBACK)
        self.assert_closed_failure(self.run_engine(apk), 'unsafe final/native/abstract/static')

    @staticmethod
    def encode_uleb(value):
        encoded = bytearray()
        while True:
            byte, value = value & 0x7f, value >> 7
            encoded.append(byte | (0x80 if value else 0))
            if not value:
                return encoded

    def test_valid_fixture_is_transformed_and_verified(self):
        r = self.run_engine(FIXTURE)
        self.assertEqual(r.returncode, 0, r.stderr)
        report = json.loads(r.stdout)
        self.assertEqual(report['packageName'], 'com.appcloner.fixture')
        self.assertEqual(report['versionCode'], '9')
        self.assertEqual(report['versionName'], '1.0')
        self.assertEqual(report['patchedApplication'], 1)
        self.assertEqual(report['patchedActivities'], 0)
        self.assertNotIn('patchedSignatureReads', report)
        self.assertEqual(report['helperDexMode'], 'merged_primary')
        self.assertTrue(report['v2Verified'])
        self.assertTrue(report['manifestVerified'])
        self.assertRegex(report['manifestSha256'], r'^[0-9a-f]{64}$')
        with zipfile.ZipFile(FIXTURE) as source:
            data = source.read('AndroidManifest.xml')
            self.assertEqual(report['manifestBytes'], len(data))
            self.assertEqual(report['manifestSha256'], hashlib.sha256(data).hexdigest())
        self.assertRegex(report['protectedContentSha256'], r'^[0-9a-f]{64}$')
        self.assertGreaterEqual(report['protectedEntryCount'], 5)
        self.assertEqual(len(report['certificateSha256']), 64)
        output = self.path / 'result.apk'
        with zipfile.ZipFile(FIXTURE) as a, zipfile.ZipFile(output) as b:
            self.assertEqual(a.read('AndroidManifest.xml'), b.read('AndroidManifest.xml'))
            for n in ['res/raw/protected.bin', 'assets/protected.bin', 'lib/arm64-v8a/libfixture.so', 'META-INF/services/preserved']:
                self.assertEqual(a.read(n), b.read(n))
            self.assertNotEqual(a.read('classes.dex'), b.read('classes.dex'))
            self.assertNotIn('META-INF/OLD.SF', b.namelist())
            for n, align in [('resources.arsc', 4), ('lib/arm64-v8a/libfixture.so', 16384)]:
                if n not in b.namelist():
                    continue
                i = b.getinfo(n)
                self.assertEqual(i.compress_type, zipfile.ZIP_STORED)
                with output.open('rb') as f:
                    f.seek(i.header_offset + 26)
                    name, extra = struct.unpack('<HH', f.read(4))
                self.assertEqual((i.header_offset + 30 + name + extra) % align, 0)

    def test_fallback_fixture_uses_activity_on_resume(self):
        result = self.run_engine(FIXTURE_FALLBACK)
        self.assertEqual(result.returncode, 0, result.stderr)
        report = json.loads(result.stdout)
        self.assertEqual(report['patchedApplication'], 0)
        self.assertEqual(report['patchedActivities'], 1)
        self.assertEqual(report['helperDexMode'], 'merged_primary')

    @unittest.skipUnless(BAIDU.exists(), 'Baidu sample APK is not available')
    def test_baidu_export_keeps_runtime_injection_and_source_certificate_asset(self):
        result = self.run_engine(BAIDU)
        self.assertEqual(result.returncode, 0, result.stderr)
        report = json.loads(result.stdout)
        self.assertGreater(report['patchedApplication'] + report['patchedActivities'], 0)
        self.assertNotIn('patchedSignatureReads', report)
        with zipfile.ZipFile(self.path / 'result.apk') as generated:
            self.assertIn('assets/dockpadding/original_cert.rsa', generated.namelist())

    def test_ratio_boundaries_fail_without_output(self):
        for ratio in [-1, 1000, '1.5', '+100', 'not-a-ratio']:
            r = self.run_engine(FIXTURE, ratio)
            self.assertNotEqual(r.returncode, 0)
            self.assertFalse((self.path / 'result.apk').exists())

    def test_duplicate_zip_entry_is_rejected(self):
        p = self.path / 'duplicate.apk'
        with zipfile.ZipFile(FIXTURE) as a, zipfile.ZipFile(p, 'w') as b:
            import copy
            for i in a.infolist(): b.writestr(copy.copy(i), a.read(i))
            b.writestr('classes.dex', a.read('classes.dex'))
        r = self.run_engine(p)
        self.assertNotEqual(r.returncode, 0)
        self.assertIn('duplicate', r.stderr.lower())
        self.assertFalse((self.path / 'result.apk').exists())

    def test_original_and_existing_success_are_never_overwritten(self):
        saved = self.path / 'saved.apk'
        saved.write_bytes(b'existing successful artifact')
        r = self.run_engine(FIXTURE, output=saved)
        self.assertNotEqual(r.returncode, 0)
        self.assertEqual(saved.read_bytes(), b'existing successful artifact')

    def test_source_equal_output_is_rejected(self):
        source = self.path / 'original.apk'
        source.write_bytes(FIXTURE.read_bytes())
        before = source.read_bytes()
        r = self.run_engine(source, output=source)
        self.assertNotEqual(r.returncode, 0)
        self.assertEqual(source.read_bytes(), before)

    def test_truncated_zip_is_rejected(self):
        p = self.path / 'corrupt.apk'
        p.write_bytes(FIXTURE.read_bytes()[:-16])
        r = self.run_engine(p)
        self.assertNotEqual(r.returncode, 0)
        self.assertFalse((self.path / 'result.apk').exists())

    def test_corrupt_stored_and_deflated_crc_are_rejected(self):
        # Corrupt a STORED entry byte (resources.arsc) without updating CRC
        raw_stored = bytearray(FIXTURE.read_bytes())
        with zipfile.ZipFile(FIXTURE) as zf:
            info = zf.getinfo('resources.arsc')
            self.assertEqual(info.compress_type, zipfile.ZIP_STORED)
            name_len, extra_len = struct.unpack_from('<HH', raw_stored, info.header_offset + 26)
            data_pos = info.header_offset + 30 + name_len + extra_len
            raw_stored[data_pos] ^= 0xff
        bad_stored = self.path / 'bad-stored-crc.apk'
        bad_stored.write_bytes(raw_stored)
        self.assert_closed_failure(self.run_engine(bad_stored), 'crc')

        # Corrupt a DEFLATED entry byte without updating CRC
        deflated_src = self.path / 'with-deflated.apk'
        with zipfile.ZipFile(FIXTURE) as orig, zipfile.ZipFile(deflated_src, 'w') as out:
            for item in orig.infolist():
                zi = copy.copy(item)
                if item.filename == 'classes.dex':
                    zi.compress_type = zipfile.ZIP_DEFLATED
                out.writestr(zi, orig.read(item))
        raw_deflated = bytearray(deflated_src.read_bytes())
        with zipfile.ZipFile(deflated_src) as zf:
            info = zf.getinfo('classes.dex')
            self.assertEqual(info.compress_type, zipfile.ZIP_DEFLATED)
            name_len, extra_len = struct.unpack_from('<HH', raw_deflated, info.header_offset + 26)
            data_pos = info.header_offset + 30 + name_len + extra_len
            raw_deflated[data_pos + info.compress_size // 2] ^= 0xff
        bad_deflated = self.path / 'bad-deflated.apk'
        bad_deflated.write_bytes(raw_deflated)
        r = self.run_engine(bad_deflated)
        self.assertNotEqual(r.returncode, 0)
        self.assertFalse((self.path / 'result.apk').exists())

    def test_progress_events_cover_all_five_steps_monotonically(self):
        r = self.run_engine(FIXTURE)
        self.assertEqual(r.returncode, 0, r.stderr)
        events = []
        for line in r.stderr.splitlines():
            if line.startswith('[') and '/5] ' in line:
                step = int(line[1:line.index('/5]')])
                rest = line[line.index('] ') + 2:]
                pct = int(rest[:rest.index('%')])
                events.append((step, pct))
        self.assertGreaterEqual(len(events), 6)
        self.assertEqual(events[0][0], 1)
        self.assertEqual(events[-1], (5, 100))
        steps_seen = {s for s, _ in events}
        self.assertEqual(steps_seen, {1, 2, 3, 4, 5})
        for (s1, p1), (s2, p2) in zip(events, events[1:]):
            self.assertLessEqual(s1, s2)
            self.assertLessEqual(p1, p2)


if __name__ == '__main__':
    unittest.main()

#!/usr/bin/env python3
"""Independent, streaming APK v2 / resource / DEX artifact verification (stdlib only)."""
import argparse
import hashlib
import json
from pathlib import Path
import re
import struct
import sys
import zipfile
import zlib

CHUNK = 1 << 20
RUNTIME = 'Lcom/appcloner/dockpadding/runtime/DockPaddingRuntime;'
SIGNATURE = 'Lcom/appcloner/dockpadding/runtime/SignatureCompatibilityRuntime;'
MATH = 'Lcom/appcloner/dockpadding/core/DockPaddingMath;'
HELPER_ASSET = 'assets/dockpadding/original_cert.rsa'


def check(condition, message):
    if not condition:
        raise ValueError(message)


def u32(data, offset=0):
    return struct.unpack_from('<I', data, offset)[0]


def lp(data, offset=0):
    check(offset + 4 <= len(data), 'truncated length prefix')
    end = offset + 4 + u32(data, offset)
    check(end <= len(data), 'length prefix out of bounds')
    return data[offset + 4:end], end


def records(data):
    result, offset = [], 0
    while offset < len(data):
        item, offset = lp(data, offset)
        result.append(item)
    return result


def der_nodes(data):
    result, p = [], 0
    while p < len(data):
        start = p
        check(p + 2 <= len(data), 'truncated DER node')
        tag, size = data[p], data[p + 1]
        p += 2
        if size & 128:
            count = size & 127
            check(0 < count <= 4 and p + count <= len(data), 'invalid DER length')
            size = int.from_bytes(data[p:p + count], 'big')
            p += count
        check(p + size <= len(data), 'DER length out of bounds')
        result.append((tag, data[p:p + size], data[start:p + size]))
        p += size
    return result


def rsa_numbers(spki):
    outer = der_nodes(spki)
    check(len(outer) == 1 and outer[0][0] == 0x30, 'SPKI is not a sequence')
    body = der_nodes(outer[0][1])
    check(len(body) == 2 and body[1][0] == 3 and body[1][1][0] == 0, 'invalid SPKI BIT STRING')
    key = der_nodes(body[1][1][1:])
    check(len(key) == 1 and key[0][0] == 0x30, 'invalid RSA key')
    ints = der_nodes(key[0][1])
    check(len(ints) == 2 and all(t[0] == 2 for t in ints), 'invalid RSA integers')
    n, e = (int.from_bytes(t[1], 'big') for t in ints)
    check(n.bit_length() == 2048 and e == 65537, 'RSA-2048 / exponent 65537 required')
    return n, e


def verify_rsa(spki, message, signature):
    n, e = rsa_numbers(spki)
    check(len(signature) == 256 and int.from_bytes(signature, 'big') < n, 'invalid RSA signature size')
    digest_info = bytes.fromhex('3031300d060960864801650304020105000420') + hashlib.sha256(message).digest()
    expected = b'\x00\x01' + b'\xff' * (256 - len(digest_info) - 3) + b'\x00' + digest_info
    check(pow(int.from_bytes(signature, 'big'), e, n).to_bytes(256, 'big') == expected,
          'RSA PKCS#1 v1.5 SHA-256 signature mismatch')


def verify_certificate(cert, spki):
    root = der_nodes(cert)
    check(len(root) == 1 and root[0][0] == 0x30, 'invalid certificate sequence')
    parts = der_nodes(root[0][1])
    check(len(parts) == 3 and parts[2][0] == 3 and parts[2][1][0] == 0, 'invalid certificate signature')
    tbs = der_nodes(parts[0][1])
    check(len(tbs) >= 7 and tbs[0][0] == 0xa0 and tbs[0][1] == b'\x02\x01\x02', 'X.509 v3 required')
    sha256_rsa = bytes.fromhex('300d06092a864886f70d01010b0500')
    check(parts[1][2] == sha256_rsa and tbs[2][2] == sha256_rsa, 'certificate algorithm mismatch')
    check(tbs[3][2] == tbs[5][2] and tbs[6][2] == spki, 'certificate issuer / subject / SPKI mismatch')
    verify_rsa(spki, parts[0][2], parts[2][1][1:])


def file_hash(path):
    digest = hashlib.sha256()
    with open(path, 'rb') as stream:
        while data := stream.read(CHUNK):
            digest.update(data)
    return digest.hexdigest()


def entry_hash(archive, item):
    digest, size = hashlib.sha256(), 0
    with archive.open(item) as stream:
        while data := stream.read(CHUNK):
            digest.update(data)
            size += len(data)
    check(size == item.file_size, 'ZIP size mismatch: ' + item.filename)
    return digest.hexdigest()


def manifest_extract_native_libs(axml):
    check(len(axml) >= 8 and struct.unpack_from('<HHI', axml, 0) == (3, 8, len(axml)), 'invalid AXML header')
    p, res_ids, strings, extract = 8, [], [], True
    while p < len(axml):
        ctype, hs, csize = struct.unpack_from('<HHI', axml, p)
        if ctype == 1:
            count, styles, flags, str_start = struct.unpack_from('<IIII', axml, p + 8)
            for i in range(count):
                off = u32(axml, p + hs + 4 * i)
                q = p + str_start + off
                if flags & 0x100:
                    n = axml[q]
                    q += 2 if n & 0x80 else 1
                    n = axml[q]
                    if n & 0x80:
                        n = ((n & 0x7f) << 8) | axml[q + 1]
                        q += 2
                    else:
                        q += 1
                    strings.append(axml[q:q + n].decode('utf8', 'replace'))
                else:
                    n = struct.unpack_from('<H', axml, q)[0]
                    q += 2
                    if n & 0x8000:
                        n = ((n & 0x7fff) << 16) | struct.unpack_from('<H', axml, q)[0]
                        q += 2
                    strings.append(axml[q:q + 2 * n].decode('utf-16le', 'replace'))
        elif ctype == 0x180:
            res_ids = list(struct.unpack_from('<' + 'I' * ((csize - 8) // 4), axml, p + 8))
        elif ctype == 0x102:
            tag = strings[u32(axml, p + 20)]
            if tag == 'application':
                start, item_size, count = struct.unpack_from('<HHH', axml, p + 24)
                for k in range(count):
                    a = p + 16 + start + k * item_size
                    name_idx = u32(axml, a + 4)
                    val_type = axml[a + 15]
                    data = u32(axml, a + 16)
                    if name_idx < len(res_ids) and res_ids[name_idx] == 0x010104ea:
                        extract = (data != 0) if val_type in (0x10, 0x11, 0x12) else False
        p += csize
    return extract


def old_signature(name):
    upper = name.upper()
    if not upper.startswith('META-INF/') or '/' in upper[9:]:
        return False
    return upper == 'META-INF/MANIFEST.MF' or upper.endswith(('.SF', '.RSA', '.DSA', '.EC')) or upper.startswith('META-INF/SIG-')


def protected(name):
    return (not name.endswith('/') and not old_signature(name) and name != HELPER_ASSET and not re.fullmatch(
        r'classes(?:[2-9]|[1-9][0-9]+)?\.dex', name)
    )


def protected_content_digest(archive):
    digest = hashlib.sha256(b'APK-DOCK-PROTECTED-ENTRIES-V1')
    count = 0
    for item in sorted(archive.infolist(), key=lambda entry: entry.filename):
        if not protected(item.filename):
            continue
        name = item.filename.encode('utf8')
        content_hash = entry_hash(archive, item)
        digest.update(struct.pack('<I', len(name)))
        digest.update(name)
        digest.update(struct.pack('<Q', item.file_size))
        digest.update(content_hash.encode('ascii'))
        count += 1
    return digest.hexdigest(), count


def verify_v2(path, source_manifest, source_entries, output_archive):
    size = path.stat().st_size
    with path.open('rb') as stream:
        stream.seek(max(0, size - 65557))
        tail = stream.read()
        relative = tail.rfind(b'PK\x05\x06')
        check(relative >= 0, 'EOCD missing')
        eocd_offset = size - len(tail) + relative
        eocd = tail[relative:]
        check(len(eocd) >= 22 and len(eocd) == 22 + struct.unpack_from('<H', eocd, 20)[0], 'invalid EOCD length')
        check(eocd[4:8] == b'\x00' * 4, 'multi-disk ZIP rejected')
        cd_size, cd_offset = u32(eocd, 12), u32(eocd, 16)
        check(cd_offset + cd_size == eocd_offset and cd_offset >= 32, 'CD/EOCD mismatch')
        stream.seek(cd_offset - 24)
        footer = stream.read(24)
        check(footer[8:] == b'APK Sig Block 42', 'APK v2 signing block missing')
        block_size = struct.unpack_from('<Q', footer)[0] + 8
        check(32 <= block_size <= CHUNK and block_size <= cd_offset and block_size % 4096 == 0,
              'signing block size / 4 KiB padding invalid')
        block_start = cd_offset - block_size
        stream.seek(block_start)
        block = stream.read(block_size)
        check(struct.unpack_from('<Q', block)[0] + 8 == block_size, 'signing block size headers differ')
        p, pairs = 8, {}
        while p < block_size - 24:
            check(p + 12 <= block_size - 24, 'truncated signing block pair')
            pair_size = struct.unpack_from('<Q', block, p)[0]
            check(pair_size >= 4 and p + 8 + pair_size <= block_size - 24, 'invalid signing block pair length')
            pair_id = u32(block, p + 8)
            check(pair_id not in pairs, 'duplicate signing block ID')
            pairs[pair_id] = block[p + 12:p + 8 + pair_size]
            p += 8 + pair_size
        check(p == block_size - 24 and set(pairs) <= {0x7109871a, 0x42726577} and 0x7109871a in pairs,
              'unexpected / missing signing scheme')
        check(not any(pairs.get(0x42726577, b'')), 'non-zero signing block padding')
        signers, end = lp(pairs[0x7109871a])
        check(end == len(pairs[0x7109871a]), 'trailing v2 bytes')
        signer_list = records(signers)
        check(len(signer_list) == 1, 'exactly one signer required')
        signer = signer_list[0]
        signed_data, p = lp(signer)
        signatures, p = lp(signer, p)
        spki, p = lp(signer, p)
        check(p == len(signer), 'trailing signer data')
        digests, p = lp(signed_data)
        certificates, p = lp(signed_data, p)
        attributes, p = lp(signed_data, p)
        check(p == len(signed_data) and not attributes, 'unexpected signed attributes')
        digest_records, sig_records, cert_list = records(digests), records(signatures), records(certificates)
        check(len(digest_records) == len(sig_records) == len(cert_list) == 1, 'single digest / signature / certificate required')
        check(u32(digest_records[0]) == u32(sig_records[0]) == 0x0103, 'v2 RSA SHA-256 algorithm mismatch')
        expected_digest, end = lp(digest_records[0], 4)
        check(end == len(digest_records[0]) and len(expected_digest) == 32, 'invalid digest record')
        signature, end = lp(sig_records[0], 4)
        check(end == len(sig_records[0]), 'invalid signature record')
        verify_certificate(cert_list[0], spki)
        verify_rsa(spki, signed_data, signature)
        modified_eocd = bytearray(eocd)
        struct.pack_into('<I', modified_eocd, 16, block_start)
        chunk_count = sum((n + CHUNK - 1) // CHUNK for n in (block_start, cd_size, len(eocd)))
        digest = hashlib.sha256(b'\x5a' + struct.pack('<I', chunk_count))
        for offset, count in ((0, block_start), (cd_offset, cd_size)):
            stream.seek(offset)
            while count:
                n = min(CHUNK, count)
                data = stream.read(n)
                check(len(data) == n, 'truncated digest section')
                digest.update(hashlib.sha256(b'\xa5' + struct.pack('<I', n) + data).digest())
                count -= n
        digest.update(hashlib.sha256(b'\xa5' + struct.pack('<I', len(eocd)) + modified_eocd).digest())
        check(digest.digest() == expected_digest, 'APK content digest mismatch')
    check(output_archive.read('AndroidManifest.xml') == source_manifest, 'manifest bytes / package / version changed')
    return {'v2Verified': True, 'certificateSha256': hashlib.sha256(cert_list[0]).hexdigest(),
            'signingBlockBytes': block_size, 'chunkCount': chunk_count}


def dex_metadata(data, ratio):
    check(data[:4] == b'dex\n' and data[7] == 0 and u32(data, 32) == len(data), 'invalid DEX header')
    check(hashlib.sha1(data[32:]).digest() == data[12:32] and zlib.adler32(data[12:]) == u32(data, 8),
          'DEX SHA-1 / Adler32 mismatch')
    def leb(p):
        value = 0
        for shift in range(0, 35, 7):
            check(p < len(data), 'truncated DEX ULEB')
            byte = data[p]
            p += 1
            value |= (byte & 127) << shift
            if byte < 128:
                return value, p
        raise ValueError('invalid DEX ULEB')
    strings = []
    for i in range(u32(data, 56)):
        _, p = leb(u32(data, u32(data, 60) + 4 * i))
        strings.append(data[p:data.index(0, p)].decode('utf8', 'replace'))
    types = [strings[u32(data, u32(data, 68) + 4 * i)] for i in range(u32(data, 64))]
    classes, attachments, applications = set(), 0, 0
    for i in range(u32(data, 96)):
        base = u32(data, 100) + 32 * i
        classes.add(types[u32(data, base)])
        p = u32(data, base + 24)
        if not p:
            continue
        counts = []
        for _ in range(4):
            n, p = leb(p)
            counts.append(n)
        for n in counts[:2]:
            for _ in range(n):
                _, p = leb(p)
                _, p = leb(p)
        for n in counts[2:]:
            method_index = 0
            for _ in range(n):
                diff, p = leb(p)
                method_index += diff
                _, p = leb(p)
                code, p = leb(p)
                if not code or ratio is None:
                    continue
                method = u32(data, 92) + 8 * method_index
                name = strings[u32(data, method + 4)]
                if name not in ('onResume', 'onCreate', 'attachBaseContext'):
                    continue
                expected = 'attach' if name == 'onResume' else 'install'
                instructions = data[code + 16:code + 16 + 2 * u32(data, code + 12)]
                units = struct.unpack('<' + 'H' * (len(instructions) // 2), instructions)
                for j in range(2, len(units) - 2):
                    if units[j] & 255 != 0x77 or units[j] >> 8 != 2:
                        continue
                    called = u32(data, 92) + 8 * units[j + 1]
                    if types[struct.unpack_from('<H', data, called)[0]] == RUNTIME and strings[u32(data, called + 4)] == expected:
                        check(units[j - 2] & 255 == 0x13 and units[j - 1] == ratio, 'injected ratio constant mismatch')
                        if name == 'onResume':
                            attachments += 1
                        else:
                            applications += 1
    return classes, attachments, applications


def verify(source, output, ratio=None, skip_native_libraries=False):
    check(source.resolve() != output.resolve(), 'source and output must differ')
    with zipfile.ZipFile(source) as a, zipfile.ZipFile(output) as b:
        original, generated = a.infolist(), b.infolist()
        check(len({i.filename for i in original}) == len(original), 'source contains duplicate entries')
        check(len({i.filename for i in generated}) == len(generated), 'output contains duplicate entries')
        check(all(not i.flag_bits & 1 for i in original + generated), 'encrypted ZIP entry rejected')
        source_names, output_names = set(a.namelist()), set(b.namelist())
        removed = {n for n in source_names if old_signature(n)}
        native_names = {n for n in source_names if n.startswith('lib/') and n.endswith('.so')}
        dex_names = lambda names: sorted((n for n in names if re.fullmatch(r'classes(?:[2-9][0-9]*|1[0-9]+)?\.dex', n)), key=lambda n: (len(n), n))
        original_dex, output_dex = dex_names(source_names), dex_names(output_names)
        output_native_names = {n for n in output_names if n.startswith('lib/') and n.endswith('.so')}
        check(output_native_names == native_names, 'native library set mismatch')
        check(source_names - removed <= output_names and
              not any(old_signature(n) for n in output_names), 'old signatures / missing entries')
        added = output_names - source_names
        expected_append = 'classes' + str(len(original_dex) + 1) + '.dex'
        source_certificates = {n for n in source_names if old_signature(n) and
                               n.upper().endswith(('.RSA', '.DSA', '.EC'))}
        expected_added = {expected_append}
        if source_certificates:
            expected_added.add(HELPER_ASSET)
        check(added <= expected_added, 'unexpected added ZIP entry')
        if source_certificates:
            check(HELPER_ASSET in output_names, 'source certificate helper asset missing')
        check(len(output_dex) in (len(original_dex), len(original_dex) + 1), 'DEX count mismatch')
        tracked, original_classes, output_classes, attachments, applications = 0, set(), set(), 0, 0
        extract_native_libs = manifest_extract_native_libs(a.read('AndroidManifest.xml'))
        with output.open('rb') as file:
            for item in generated:
                name = item.filename
                if name in source_names and name not in original_dex:
                    source_item = a.getinfo(name)
                    check(source_item.file_size == item.file_size and entry_hash(a, source_item) == entry_hash(b, item),
                          'entry content changed: ' + name)
                if protected(name):
                    tracked += 1
                is_so = not item.is_dir() and name.startswith('lib/') and name.endswith('.so')
                if name == 'resources.arsc':
                    check(item.compress_type == zipfile.ZIP_STORED, 'resources.arsc must be STORED')
                    align = 4
                elif is_so:
                    src_stored = name in source_names and a.getinfo(name).compress_type == zipfile.ZIP_STORED
                    if not extract_native_libs or src_stored:
                        check(item.compress_type == zipfile.ZIP_STORED, 'native library must be STORED: ' + name)
                        align = 16384
                    else:
                        check(item.compress_type == zipfile.ZIP_DEFLATED, 'compressed native library should remain DEFLATED: ' + name)
                        align = 1
                elif not item.is_dir() and item.compress_type == zipfile.ZIP_STORED:
                    align = 4
                else:
                    align = 1
                if align > 1:
                    check(item.compress_type == zipfile.ZIP_STORED, 'entry must be STORED: ' + name)
                    file.seek(item.header_offset + 26)
                    n, extra = struct.unpack('<HH', file.read(4))
                    check((item.header_offset + 30 + n + extra) % align == 0, 'entry alignment mismatch: ' + name)
                    file.seek(item.header_offset + 30 + n)
                    extra_data, pos, ids = file.read(extra), 0, []
                    while pos < len(extra_data):
                        check(pos + 4 <= len(extra_data), 'invalid alignment extra')
                        tag, size = struct.unpack_from('<HH', extra_data, pos)
                        if tag == 0xd935:
                            check(tag not in ids and size >= 2 and pos + 6 <= len(extra_data) and
                                  struct.unpack_from('<H', extra_data, pos + 4)[0] == align,
                                  'invalid alignment field: ' + name)
                        ids.append(tag)
                        pos += 4 + size
                    check(pos == len(extra_data) and 0xd935 in ids, 'alignment extra 0xd935 missing')
        for name in original_dex:
            classes, _, _ = dex_metadata(a.read(name), None)
            check(not original_classes & classes, 'duplicate source class')
            original_classes |= classes
        for name in output_dex:
            classes, count, app_count = dex_metadata(b.read(name), ratio)
            check(not output_classes & classes, 'duplicate output class')
            output_classes |= classes
            attachments += count
            applications += app_count
        check(output_classes == original_classes | {RUNTIME, MATH, SIGNATURE}, 'source classes changed / helper classes missing')
        if ratio is not None:
            check(attachments + applications > 0, 'no matching lifecycle injection found')
        result = verify_v2(output, a.read('AndroidManifest.xml'), source_names, b)
        source_manifest = a.read('AndroidManifest.xml')
        protected_digest, protected_count = protected_content_digest(a)
        result.update({'inputSha256': file_hash(source), 'outputSha256': file_hash(output),
                       'manifestSha256': hashlib.sha256(source_manifest).hexdigest(),
                       'manifestBytes': len(source_manifest), 'manifestVerified': True,
                       'protectedContentSha256': protected_digest, 'protectedEntryCount': protected_count,
                       'skipNativeLibraries': skip_native_libraries,
                       'nativeLibrariesPreserved': len(native_names),
                       'trackedEntryCount': tracked, 'sourceDexCount': len(original_dex),
                       'outputDexCount': len(output_dex), 'injectedOnResumeCount': attachments,
                       'injectedApplicationCount': applications,
                       'helperDexMode': 'appended_dex' if len(output_dex) == len(original_dex) + 1 else 'merged_primary'})
        return result


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument('source', type=Path)
    parser.add_argument('output', type=Path)
    parser.add_argument('--ratio-tenths', type=int)
    parser.add_argument('--skip-native-libraries', action='store_true')
    parser.add_argument('--json', type=Path)
    args = parser.parse_args()
    try:
        check(args.ratio_tenths is None or 0 <= args.ratio_tenths <= 999, 'ratio must be 0..999')
        result = verify(args.source, args.output, args.ratio_tenths, args.skip_native_libraries)
        text = json.dumps(result, ensure_ascii=False, indent=2) + '\n'
        if args.json:
            args.json.write_text(text, encoding='utf8')
        print(text, end='')
        return 0
    except (ValueError, OSError, zipfile.BadZipFile, struct.error, IndexError) as error:
        print(json.dumps({'verified': False, 'error': str(error)}, ensure_ascii=False), file=sys.stderr)
        return 1


if __name__ == '__main__':
    sys.exit(main())

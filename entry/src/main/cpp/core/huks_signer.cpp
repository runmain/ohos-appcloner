#include "huks_signer.h"
#include <algorithm>
#include <cerrno>
#include <cstring>
#include <ctime>
#include <fcntl.h>
#include <mutex>
#include <unistd.h>
#include <mbedtls/pk.h>
#include <mbedtls/rsa.h>
#include <mbedtls/x509_crt.h>
#ifndef DOCK_DESKTOP
#include <huks/native_huks_api.h>
#include <huks/native_huks_param.h>
#endif

namespace dock {
namespace {
std::mutex identityMutex;
const Bytes kSignatureAlgorithm{0x30,0x0d,0x06,0x09,0x2a,0x86,0x48,0x86,0xf7,0x0d,0x01,0x01,0x0b,0x05,0x00};
struct Key {
    mbedtls_pk_context value;
    Key() { mbedtls_pk_init(&value); }
    ~Key() { mbedtls_pk_free(&value); }
};
struct Certificate {
    mbedtls_x509_crt value;
    Certificate() { mbedtls_x509_crt_init(&value); }
    ~Certificate() { mbedtls_x509_crt_free(&value); }
};
int randomBytes(void*, unsigned char* output, size_t count) {
    int fd = ::open("/dev/urandom", O_RDONLY | O_CLOEXEC);
    if (fd < 0) return -1;
    size_t done = 0;
    while (done < count) {
        ssize_t n = ::read(fd, output + done, count - done);
        if (n < 0 && errno == EINTR) continue;
        if (n <= 0) { ::close(fd); return -1; }
        done += static_cast<size_t>(n);
    }
    ::close(fd); return 0;
}
Bytes publicDer(mbedtls_pk_context& key) {
    Bytes data(4096); int n = mbedtls_pk_write_pubkey_der(&key, data.data(), data.size());
    require(n > 0, "HUKS_KEY", "cannot encode public SPKI"); return slice(data, data.size() - n, n);
}
Bytes tlv(uint8_t tag, const Bytes& value) {
    Bytes r{tag};
    if (value.size() < 128) r.push_back(value.size());
    else { size_t n = value.size(); Bytes length; while (n != 0) { length.insert(length.begin(), n & 255); n >>= 8; } r.push_back(0x80 | length.size()); append(r, length); }
    append(r, value); return r;
}
Bytes join(std::initializer_list<Bytes> values) { Bytes b; for (const auto& v : values) append(b, v); return b; }
Bytes integer(Bytes value) { while (value.size() > 1 && value[0] == 0) value.erase(value.begin()); if (value.empty()) value.push_back(0); if (value[0] & 128) value.insert(value.begin(), 0); return tlv(2, value); }
Bytes distinguishedName() {
    auto attribute = [](uint8_t oid, const std::string& text) { return tlv(0x31, tlv(0x30, join({tlv(6, Bytes{0x55,0x04,oid}), tlv(0x0c, Bytes(text.begin(), text.end()))}))); };
    return tlv(0x30, join({attribute(3, "AppCloner Local Signer"), attribute(10, "AppCloner"), attribute(11, "HarmonyOS")}));
}
Bytes timeDer(const std::tm& date) {
    char buffer[32]{}; bool utc = date.tm_year + 1900 < 2050;
    require(std::strftime(buffer, sizeof(buffer), utc ? "%y%m%d%H%M%SZ" : "%Y%m%d%H%M%SZ", &date) != 0, "HUKS_KEY", "cannot encode certificate time");
    return tlv(utc ? 0x17 : 0x18, Bytes(buffer, buffer + std::strlen(buffer)));
}
Bytes makeCertificate(Signer& signer) {
    Bytes serial(8); require(randomBytes(nullptr, serial.data(), serial.size()) == 0, "HUKS_KEY", "secure serial generation failed"); serial[0] &= 127; serial[0] |= 1;
    time_t now = std::time(nullptr), before = now - 86400; std::tm start{}, end{}; require(gmtime_r(&before, &start) != nullptr && gmtime_r(&now, &end) != nullptr, "HUKS_KEY", "invalid system UTC clock"); end.tm_year += 30;
    if (end.tm_mon == 1 && end.tm_mday == 29) end.tm_mday = 28;
    Bytes name = distinguishedName();
    Bytes basic = tlv(0x30, join({tlv(6, Bytes{0x55,0x1d,0x13}), tlv(4, tlv(0x30, {}))}));
    Bytes usage = tlv(0x30, join({tlv(6, Bytes{0x55,0x1d,0x0f}), tlv(1, Bytes{0xff}), tlv(4, tlv(3, Bytes{7,0x80}))}));
    Bytes tbs = tlv(0x30, join({tlv(0xa0, integer(Bytes{2})), integer(serial), kSignatureAlgorithm, name, tlv(0x30, join({timeDer(start), timeDer(end)})), name, signer.publicKey(), tlv(0xa3, tlv(0x30, join({basic, usage})))}));
    Bytes signature = signer.signSha256Pkcs1v15(tbs); Bytes bitString{0}; append(bitString, signature);
    Bytes cert = tlv(0x30, join({tbs, kSignatureAlgorithm, tlv(3, bitString)})); verifyCertificate(cert, signer.publicKey()); return cert;
}
struct DerField { uint8_t tag; size_t begin, content, end; };
DerField readDer(const Bytes& b, size_t& cursor, size_t end) {
    require(cursor + 2 <= end, "VERIFY", "truncated DER"); DerField field{b[cursor], cursor, 0, 0}; ++cursor; size_t length = b[cursor++];
    if (length & 128) { size_t n = length & 127; require(n > 0 && n <= 4 && cursor + n <= end && b[cursor] != 0, "VERIFY", "non-canonical DER length"); length = 0; for (size_t i = 0; i < n; ++i) length = (length << 8) | b[cursor++]; require(length >= 128, "VERIFY", "non-canonical DER length"); }
    require(length <= end - cursor, "VERIFY", "DER length out of bounds"); field.content = cursor; field.end = cursor + length; cursor = field.end; return field;
}
#ifdef DOCK_DESKTOP
class DeviceSigner final : public Signer {
    Key key_;
    Bytes public_, cert_;
public:
    DeviceSigner(const std::string& path, bool initialize) {
        const std::string keyPath = path + ".desktop-test-key.der"; bool hasKey = std::filesystem::exists(keyPath), hasCert = std::filesystem::exists(path);
        require(hasKey == hasCert, "HUKS_KEY", "desktop test key/certificate state mismatch");
        require(hasKey || initialize, "HUKS_KEY", "signing identity not initialized");
        if (hasKey) {
            Bytes data = readFile(keyPath, 16384); require(mbedtls_pk_parse_key(&key_.value, data.data(), data.size(), nullptr, 0, randomBytes, nullptr) == 0, "HUKS_KEY", "invalid desktop test key");
        } else {
            require(mbedtls_pk_setup(&key_.value, mbedtls_pk_info_from_type(MBEDTLS_PK_RSA)) == 0 && mbedtls_rsa_gen_key(mbedtls_pk_rsa(key_.value), randomBytes, nullptr, 2048, 65537) == 0, "HUKS_KEY", "desktop test RSA generation failed");
        }
        require(mbedtls_pk_get_type(&key_.value) == MBEDTLS_PK_RSA && mbedtls_pk_get_bitlen(&key_.value) == 2048, "HUKS_KEY", "RSA-2048 identity required"); public_ = publicDer(key_.value);
        if (hasCert) cert_ = readFile(path, 16384);
        else {
            cert_ = makeCertificate(*this); Bytes keyData(8192); int n = mbedtls_pk_write_key_der(&key_.value, keyData.data(), keyData.size()); require(n > 0, "HUKS_KEY", "cannot encode desktop test key"); atomicWrite(keyPath, slice(keyData, keyData.size() - n, n)); atomicWrite(path, cert_);
        }
        verifyCertificate(cert_, public_);
    }
    const Bytes& certificate() const override { return cert_; }
    const Bytes& publicKey() const override { return public_; }
    Bytes signSha256Pkcs1v15(const Bytes& data) override {
        Bytes hash = sha256(data), signature(256); size_t length = 0;
        require(mbedtls_pk_sign(&key_.value, MBEDTLS_MD_SHA256, hash.data(), hash.size(), signature.data(), signature.size(), &length, randomBytes, nullptr) == 0 && length == 256, "SIGN_V2", "desktop test RSA signing failed"); return signature;
    }
};
#else
void huks(const OH_Huks_Result& result, const std::string& operation) { require(result.errorCode == OH_HUKS_SUCCESS, "HUKS_KEY", operation + " failed (" + std::to_string(result.errorCode) + ")", result.errorCode); }
struct Parameters {
    OH_Huks_ParamSet* value = nullptr;
    explicit Parameters(uint32_t purpose, bool generation = false) {
        huks(OH_Huks_InitParamSet(&value), "InitParamSet");
        std::vector<OH_Huks_Param> params;
        auto add = [&](uint32_t tag, uint32_t number) { OH_Huks_Param p{}; p.tag = tag; p.uint32Param = number; params.push_back(p); };
        add(OH_HUKS_TAG_ALGORITHM, OH_HUKS_ALG_RSA); add(OH_HUKS_TAG_PURPOSE, purpose); add(OH_HUKS_TAG_DIGEST, OH_HUKS_DIGEST_SHA256); add(OH_HUKS_TAG_PADDING, OH_HUKS_PADDING_PKCS1_V1_5); add(OH_HUKS_TAG_AUTH_STORAGE_LEVEL, OH_HUKS_AUTH_STORAGE_LEVEL_CE);
        if (generation) { add(OH_HUKS_TAG_KEY_SIZE, OH_HUKS_RSA_KEY_SIZE_2048); add(OH_HUKS_TAG_KEY_STORAGE_FLAG, OH_HUKS_STORAGE_PERSISTENT); }
        try { huks(OH_Huks_AddParams(value, params.data(), params.size()), "AddParams"); huks(OH_Huks_BuildParamSet(&value), "BuildParamSet"); } catch (...) { OH_Huks_FreeParamSet(&value); throw; }
    }
    ~Parameters() { OH_Huks_FreeParamSet(&value); }
};
OH_Huks_Blob aliasBlob() { return OH_Huks_Blob{sizeof(kKeyAlias) - 1, reinterpret_cast<uint8_t*>(const_cast<char*>(kKeyAlias))}; }
bool keyExists() { auto alias = aliasBlob(); auto result = OH_Huks_IsKeyItemExist(&alias, nullptr); if (result.errorCode == OH_HUKS_ERR_CODE_ITEM_NOT_EXIST) return false; huks(result, "IsKeyItemExist"); return true; }
Bytes exportPublic() {
    auto alias = aliasBlob(); Bytes raw(4096); OH_Huks_Blob output{static_cast<uint32_t>(raw.size()), raw.data()}; huks(OH_Huks_ExportPublicKeyItem(&alias, nullptr, &output), "ExportPublicKeyItem"); raw.resize(output.size); Key key;
    if (!raw.empty() && raw[0] == 0x30) require(mbedtls_pk_parse_public_key(&key.value, raw.data(), raw.size()) == 0, "HUKS_KEY", "invalid HUKS SPKI public key");
    else {
        require(raw.size() >= sizeof(OH_Huks_PubKeyInfo) && u32(raw, 0) == OH_HUKS_ALG_RSA && u32(raw, 4) == 2048 && u32(raw, 8) == 256 && u32(raw, 12) > 0 && u32(raw, 12) <= 8 && sizeof(OH_Huks_PubKeyInfo) + 256 + u32(raw, 12) == raw.size(), "HUKS_KEY", "invalid HUKS RSA public key layout");
        require(mbedtls_pk_setup(&key.value, mbedtls_pk_info_from_type(MBEDTLS_PK_RSA)) == 0, "HUKS_KEY", "RSA public key init failed"); auto rsa = mbedtls_pk_rsa(key.value); size_t header = sizeof(OH_Huks_PubKeyInfo);
        require(mbedtls_rsa_import_raw(rsa, raw.data() + header, 256, nullptr, 0, nullptr, 0, nullptr, 0, raw.data() + header + 256, u32(raw, 12)) == 0 && mbedtls_rsa_complete(rsa) == 0 && mbedtls_rsa_check_pubkey(rsa) == 0, "HUKS_KEY", "HUKS RSA public key import failed");
    }
    require(mbedtls_pk_get_type(&key.value) == MBEDTLS_PK_RSA && mbedtls_pk_get_bitlen(&key.value) == 2048, "HUKS_KEY", "HUKS key must be RSA-2048"); return publicDer(key.value);
}
class DeviceSigner final : public Signer {
    Bytes public_, cert_;
public:
    DeviceSigner(const std::string& path, bool initialize) {
        bool hasKey = keyExists(), hasCert = std::filesystem::exists(path); require(hasKey == hasCert, "HUKS_KEY", "persistent HUKS key/certificate state mismatch"); require(hasKey || initialize, "HUKS_KEY", "signing identity not initialized");
        if (!hasKey) { auto alias = aliasBlob(); Parameters params(OH_HUKS_KEY_PURPOSE_SIGN | OH_HUKS_KEY_PURPOSE_VERIFY, true); huks(OH_Huks_GenerateKeyItem(&alias, params.value, nullptr), "GenerateKeyItem"); }
        public_ = exportPublic();
        if (hasCert) cert_ = readFile(path, 16384); else { cert_ = makeCertificate(*this); atomicWrite(path, cert_); }
        verifyCertificate(cert_, public_);
    }
    const Bytes& certificate() const override { return cert_; }
    const Bytes& publicKey() const override { return public_; }
    Bytes signSha256Pkcs1v15(const Bytes& data) override {
        auto alias = aliasBlob(); Parameters parameters(OH_HUKS_KEY_PURPOSE_SIGN); Bytes handleBytes(8), tokenBytes(64), updateBytes(256), signature(256); OH_Huks_Blob handle{8, handleBytes.data()}, token{64, tokenBytes.data()};
        huks(OH_Huks_InitSession(&alias, parameters.value, &handle, &token), "InitSession"); bool active = true;
        try {
            OH_Huks_Blob input{static_cast<uint32_t>(data.size()), const_cast<uint8_t*>(data.data())}, update{256, updateBytes.data()}; huks(OH_Huks_UpdateSession(&handle, parameters.value, &input, &update), "UpdateSession");
            uint8_t dummy = 0; OH_Huks_Blob empty{0, &dummy}, output{256, signature.data()}; huks(OH_Huks_FinishSession(&handle, parameters.value, &empty, &output), "FinishSession"); active = false; require(output.size == 256, "SIGN_V2", "HUKS RSA signature length mismatch"); return signature;
        } catch (...) { if (active) OH_Huks_AbortSession(&handle, parameters.value); throw; }
    }
};
#endif
}
void verifyRsaSignature(const Bytes& publicKey, const Bytes& data, const Bytes& signature) {
    Key key; require(mbedtls_pk_parse_public_key(&key.value, publicKey.data(), publicKey.size()) == 0 && mbedtls_pk_get_type(&key.value) == MBEDTLS_PK_RSA && mbedtls_pk_get_bitlen(&key.value) == 2048 && signature.size() == 256, "VERIFY", "invalid RSA-2048 signature/public key"); Bytes hash = sha256(data);
    require(mbedtls_pk_verify(&key.value, MBEDTLS_MD_SHA256, hash.data(), hash.size(), signature.data(), signature.size()) == 0, "VERIFY", "RSA PKCS1-v1.5 SHA-256 signature verification failed");
}
void verifyCertificate(const Bytes& cert, const Bytes& publicKey) {
    Certificate parsed; require(mbedtls_x509_crt_parse_der(&parsed.value, cert.data(), cert.size()) == 0 && parsed.value.version == 3 && parsed.value.next == nullptr, "VERIFY", "invalid X.509 v3 DER certificate");
    require(parsed.value.issuer_raw.len == parsed.value.subject_raw.len && std::memcmp(parsed.value.issuer_raw.p, parsed.value.subject_raw.p, parsed.value.issuer_raw.len) == 0 && publicDer(parsed.value.pk) == publicKey, "VERIFY", "certificate issuer/subject/public key mismatch");
    size_t cursor = 0; DerField root = readDer(cert, cursor, cert.size()); require(root.tag == 0x30 && cursor == cert.size(), "VERIFY", "invalid certificate DER wrapper"); cursor = root.content; DerField tbs = readDer(cert, cursor, root.end), algorithm = readDer(cert, cursor, root.end), signature = readDer(cert, cursor, root.end);
    require(tbs.tag == 0x30 && slice(cert, algorithm.begin, algorithm.end - algorithm.begin) == kSignatureAlgorithm && signature.tag == 3 && signature.end - signature.content == 257 && cert[signature.content] == 0 && cursor == root.end, "VERIFY", "certificate signature algorithm/format mismatch");
    verifyRsaSignature(publicKey, slice(cert, tbs.begin, tbs.end - tbs.begin), slice(cert, signature.content + 1, 256));
}
std::unique_ptr<Signer> createSigner(const std::string& path) { std::lock_guard<std::mutex> guard(identityMutex); return std::make_unique<DeviceSigner>(path, true); }
std::optional<std::string> signerFingerprint(const std::string& path) {
    std::lock_guard<std::mutex> guard(identityMutex);
#ifdef DOCK_DESKTOP
    bool key = std::filesystem::exists(path + ".desktop-test-key.der");
#else
    bool key = keyExists();
#endif
    bool cert = std::filesystem::exists(path); require(key == cert, "HUKS_KEY", "persistent key/certificate state mismatch"); if (!key) return std::nullopt; DeviceSigner signer(path, false); return hex(sha256(signer.certificate()));
}
}

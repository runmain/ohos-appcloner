#pragma once
#include "common.h"
#include <memory>
#include <optional>
namespace dock {
constexpr char kKeyAlias[] = "apk_dock_padding_v1";
class Signer {
public:
    virtual ~Signer() = default;
    virtual const Bytes& certificate() const = 0;
    virtual const Bytes& publicKey() const = 0;
    virtual Bytes signSha256Pkcs1v15(const Bytes& data) = 0;
};
std::unique_ptr<Signer> createSigner(const std::string& certificatePath);
std::optional<std::string> signerFingerprint(const std::string& certificatePath);
void verifyCertificate(const Bytes& certificate, const Bytes& publicKey);
void verifyRsaSignature(const Bytes& publicKey, const Bytes& data, const Bytes& signature);
}

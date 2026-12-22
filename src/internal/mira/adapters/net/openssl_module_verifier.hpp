#pragma once

#include <mira/tool_module_registry.hpp>

#include <map>
#include <string>
#include <utility>

namespace mira::adapters::net {

// Deployment-pinned Ed25519 keys. Both raw public keys and detached signatures
// use canonical padded Base64. The message is the unsigned manifest SHA-256 bytes.
class OpenSslModuleVerifier final : public IModuleSignatureVerifier {
  public:
    using PublicKeys = std::map<std::string, std::string, std::less<>>;
    explicit OpenSslModuleVerifier(PublicKeys keys) : keys_(std::move(keys)) {}

    [[nodiscard]] bool verify(std::string_view signer, std::string_view algorithm,
                              std::string_view signature, const Hash &signed_digest) override;

  private:
    const PublicKeys keys_;
};

} // namespace mira::adapters::net

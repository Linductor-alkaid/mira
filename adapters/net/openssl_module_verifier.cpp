#include <mira/adapters/net/openssl_module_verifier.hpp>

#include <openssl/evp.h>

#include <algorithm>
#include <array>
#include <memory>

namespace mira::adapters::net {
namespace {
// EVP_DecodeBlock counts padding bytes in the output. Round-trip the exact
// expected length to reject whitespace, misplaced padding and nonzero pad bits.
template <std::size_t N> bool decode(std::string_view text, std::array<unsigned char, N> &bytes) {
    constexpr std::size_t encoded = 4 * ((N + 2) / 3);
    if (text.size() != encoded)
        return false;
    std::array<unsigned char, encoded / 4 * 3> padded{};
    const auto *input = reinterpret_cast<const unsigned char *>(text.data());
    if (EVP_DecodeBlock(padded.data(), input, static_cast<int>(encoded)) !=
        static_cast<int>(padded.size()))
        return false;
    std::array<unsigned char, encoded + 1> canonical{};
    if (EVP_EncodeBlock(canonical.data(), padded.data(), static_cast<int>(N)) !=
            static_cast<int>(encoded) ||
        !std::equal(input, input + encoded, canonical.begin()))
        return false;
    std::copy_n(padded.begin(), N, bytes.begin());
    return true;
}
} // namespace

bool OpenSslModuleVerifier::verify(std::string_view signer, std::string_view algorithm,
                                   std::string_view signature, const Hash &signed_digest) {
    const auto found = keys_.find(signer);
    if (signer.empty() || found == keys_.end() || algorithm != "ed25519")
        return false;
    std::array<unsigned char, 32> key{};
    std::array<unsigned char, 64> sig{};
    if (!decode(found->second, key) || !decode(signature, sig))
        return false;
    std::unique_ptr<EVP_PKEY, decltype(&EVP_PKEY_free)> public_key(
        EVP_PKEY_new_raw_public_key(EVP_PKEY_ED25519, nullptr, key.data(), key.size()),
        EVP_PKEY_free);
    std::unique_ptr<EVP_MD_CTX, decltype(&EVP_MD_CTX_free)> ctx(EVP_MD_CTX_new(), EVP_MD_CTX_free);
    return public_key && ctx &&
           EVP_DigestVerifyInit(ctx.get(), nullptr, nullptr, nullptr, public_key.get()) == 1 &&
           EVP_DigestVerify(ctx.get(), sig.data(), sig.size(), signed_digest.bytes.data(),
                            signed_digest.bytes.size()) == 1;
}
} // namespace mira::adapters::net

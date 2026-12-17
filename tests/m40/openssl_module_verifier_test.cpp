#include "signed_listing.hpp"
#include "support/test.hpp"
#include <mira/adapters/net/openssl_module_verifier.hpp>

using namespace mira;
using namespace mira::testing;
using adapters::net::OpenSslModuleVerifier;

int main() {
    auto digest =
        digest_from_hex("cf77cd1920fb1c7d143c39a49a9a3f06263fa4cb73e35237bd4baa07bc363daa");
    MIRA_CHECK(digest);
    OpenSslModuleVerifier verifier(
        OpenSslModuleVerifier::PublicKeys{{"fixture", listing_public_key},
                                          {"other", "11qYAYKxCrfVS/7TyWQHOg7hcvPapiMlrwIaaPcHURo="},
                                          {"invalid", "broken"}});
    const auto verify = [&](std::string_view signature) {
        return verifier.verify("fixture", "ed25519", signature, *digest);
    };
    MIRA_CHECK(verify(listing_signature));
    for (auto signer : {"", "unknown", "invalid", "other"})
        MIRA_CHECK(!verifier.verify(signer, "ed25519", listing_signature, *digest));
    MIRA_CHECK(!verifier.verify("fixture", "ed25519-ref", listing_signature, *digest));
    MIRA_CHECK(!verify(std::string_view(listing_signature).substr(1)));
    std::string forged = listing_signature;
    forged.front() = 'd';
    MIRA_CHECK(!verify(forged));
    forged = listing_signature;
    forged[85] = 'R'; // Same bytes, noncanonical padding bits.
    MIRA_CHECK(!verify(forged));
    forged[85] = '\0';
    MIRA_CHECK(!verify(forged));
    digest->bytes.front() ^= 1;
    MIRA_CHECK(!verify(listing_signature));
    return 0;
}

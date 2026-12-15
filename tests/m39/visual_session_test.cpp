#include "support/test.hpp"
#include <mira/adapters/mirador/visual_session.hpp>

int main() {
    using mira::perception::VisualSession;
    MIRA_CHECK(!VisualSession::create({""}));
    MIRA_CHECK(!VisualSession::create({"one", 0, 128}));
    MIRA_CHECK(!VisualSession::create({"one"}, mirador::ContinuousPerceptionOptions{"other"}));
    auto plain = VisualSession::create({"plain"});
    MIRA_CHECK(plain && !plain.take_value().continuous());
    auto result =
        VisualSession::create({"one", 1024, 2048}, mirador::ContinuousPerceptionOptions{});
    MIRA_CHECK(result);
    auto session = result.take_value();
    MIRA_CHECK(session.continuous() && session.continuous()->source_id() == "one");
    const auto epoch = session.continuous()->source_epoch();
    const std::byte payload[]{std::byte{9}};
    MIRA_CHECK(session.compute().frame_cache().insert(1, payload));
    MIRA_CHECK(session.compute().frame_cache().contains(1));
    MIRA_CHECK(session.reset_source());
    MIRA_CHECK(!session.compute().frame_cache().contains(1));
    MIRA_CHECK(session.compute().frame_cache().max_bytes() == 1024);
    MIRA_CHECK(session.compute().result_cache().max_bytes() == 2048);
    MIRA_CHECK(session.continuous()->source_epoch() == epoch + 1);
    return 0;
}

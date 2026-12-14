#include "support/m36_support.hpp"
#include "support/test.hpp"

#include <mira/social_mention_inference.hpp>
#include <mira/sqlite_social_directory.hpp>

namespace {
using namespace mira;
using namespace mira::testing;

int scoped_identity_and_revision_resolution() {
    MemoryAgentFixture fixture;
    const SocialEnvironmentKey team{fixture.principal.tenant_id, Id128::generate()};
    const SocialEnvironmentKey project{team.tenant, Id128::generate()};
    const SocialEnvironmentKey foreign{TenantId::generate(), team.environment};
    const SocialObjectKey first{team, Id128::generate()};
    const SocialObjectKey second{team, Id128::generate()};
    const SocialObjectKey same_object_other_environment{project, first.object};
    SqliteSocialDirectoryOptions options;
    options.path = fixture.root / "social.db";
    options.max_objects = 3;
    auto opened = SqliteSocialDirectory::open(fixture.executor, options);
    MIRA_CHECK(opened);
    auto directory = std::move(opened).value();
    const auto with = [&](const SocialObjectKey &key, const SocialObjectIdentity &identity) {
        return fixture.executor.submit_auto([&] { return directory->activate(key, identity); })
            .get();
    };

    MIRA_CHECK(!with(first, {0, {"Mira"}}));
    MIRA_CHECK(!with(first, {1, {"Mira", " mira "}}));
    MIRA_CHECK(!with(first, {1, {default_forbidden_content_markers().front()}}));
    MIRA_CHECK(with(first, {1, {" 陈工 ", "Alicia   Chen"}}));
    MIRA_CHECK(with(first, {1, {"Alicia   Chen", " 陈工 "}}));
    const auto conflict = with(first, {1, {"different"}});
    MIRA_CHECK(!conflict && conflict.error().code == ErrorCode::DataLoss);
    MIRA_CHECK(with(second, {3, {"陈工"}}));
    MIRA_CHECK(with(same_object_other_environment, {1, {"陈工"}}));

    const auto ambiguous = directory->resolve(team, " 陈工", 1);
    MIRA_CHECK(ambiguous && ambiguous.value().resolution == SocialAliasResolution::Ambiguous &&
               ambiguous.value().truncated && ambiguous.value().matches.size() == 1);
    const auto all = directory->resolve(team, "陈工");
    MIRA_CHECK(all && all.value().matches.size() == 2 && !all.value().truncated);
    const auto local = directory->resolve(project, "陈工");
    MIRA_CHECK(local && local.value().resolution == SocialAliasResolution::Unique &&
               local.value().matches.front().key == same_object_other_environment);
    MIRA_CHECK(directory->resolve(foreign, "陈工").value().matches.empty());
    MIRA_CHECK(!directory->read({foreign, first.object}).value());
    MIRA_CHECK(directory->resolve(team, " alICia\t cHen ").value().matches.front().key == first);
    MIRA_CHECK(directory->resolve(team, "陈").value().resolution == SocialAliasResolution::Missing);
    MIRA_CHECK(!directory->resolve(team, "陈工", 0));

    const auto over_capacity = with({foreign, Id128::generate()}, {1, {"another"}});
    MIRA_CHECK(!over_capacity && over_capacity.error().code == ErrorCode::ResourceExhausted);
    MIRA_CHECK(with(first, {2, {"A. Chen"}}));
    const auto stale = with(first, {1, {"陈工"}});
    MIRA_CHECK(!stale && stale.error().code == ErrorCode::InvalidState);
    MIRA_CHECK(directory->resolve(team, "陈工").value().matches.front().key == second);
    MIRA_CHECK(directory->close());
    MIRA_CHECK(!directory->read(first));
    directory.reset();

    opened = SqliteSocialDirectory::open(fixture.executor, options);
    MIRA_CHECK(opened);
    directory = std::move(opened).value();
    const auto current = directory->read(first);
    MIRA_CHECK(current && current.value() && current.value()->revision == 2);
    MIRA_CHECK(current.value()->aliases == std::vector<std::string>{"A. Chen"});
    MIRA_CHECK(directory->resolve(team, "a. CHEN").value().matches.front().revision == 2);

    MIRA_CHECK(directory->erase_object(first) && directory->erase_object(first));
    MIRA_CHECK(directory->resolve(team, "A. Chen").value().matches.empty());
    MIRA_CHECK(!directory->read(first).value());
    MIRA_CHECK(!with(first, {3, {"replayed"}}));
    MIRA_CHECK(directory->erase_environment(project) && directory->erase_environment(project));
    MIRA_CHECK(directory->resolve(project, "陈工").value().matches.empty());
    MIRA_CHECK(directory->resolve(team, "陈工").value().matches.front().key == second);
    MIRA_CHECK(directory->close());
    directory.reset();

    opened = SqliteSocialDirectory::open(fixture.executor, options);
    MIRA_CHECK(opened);
    directory = std::move(opened).value();
    const auto erased_object = with(first, {4, {"replayed object"}});
    MIRA_CHECK(!erased_object && erased_object.error().code == ErrorCode::PermissionDenied);
    const auto erased_environment = with(same_object_other_environment, {2, {"replayed env"}});
    MIRA_CHECK(!erased_environment &&
               erased_environment.error().code == ErrorCode::PermissionDenied);
    MIRA_CHECK(directory->resolve(project, "陈工").value().matches.empty());
    MIRA_CHECK(directory->resolve(team, "陈工").value().matches.front().key == second);
    return 0;
}

int failed_erasure_fences_until_host_retry() {
    MemoryAgentFixture fixture;
    const SocialEnvironmentKey team{fixture.principal.tenant_id, Id128::generate()};
    const SocialObjectKey existing{team, Id128::generate()};
    const SocialObjectKey unseen{team, Id128::generate()};
    SqliteSocialDirectoryOptions options;
    options.path = fixture.root / "social.db";
    options.max_objects = 1;
    options.max_environments = 1;
    auto opened = SqliteSocialDirectory::open(fixture.executor, options);
    MIRA_CHECK(opened);
    auto directory = std::move(opened).value();
    MIRA_CHECK(directory->activate(existing, {1, {"owner"}}));
    const auto failed = directory->erase_object(unseen);
    MIRA_CHECK(!failed && failed.error().code == ErrorCode::ResourceExhausted);
    const auto fenced = directory->resolve(team, "owner");
    MIRA_CHECK(!fenced && fenced.error().code == ErrorCode::Unavailable);
    MIRA_CHECK(!directory->activate(existing, {2, {"new owner"}}));
    MIRA_CHECK(directory->close());
    directory.reset();

    options.max_objects = 2;
    opened = SqliteSocialDirectory::open(fixture.executor, options);
    MIRA_CHECK(opened);
    directory = std::move(opened).value();
    MIRA_CHECK(directory->erase_object(unseen));
    MIRA_CHECK(!directory->activate(unseen, {1, {"late candidate"}}));
    MIRA_CHECK(directory->resolve(team, "owner").value().matches.front().key == existing);
    MIRA_CHECK(directory->erase_environment(team));
    MIRA_CHECK(directory->resolve(team, "owner").value().matches.empty());
    return 0;
}

int source_accounts_survive_reopen_and_respect_erasure() {
    MemoryAgentFixture fixture;
    const SocialEnvironmentKey community{fixture.principal.tenant_id, Id128::generate()};
    const SocialEnvironmentKey other_room{community.tenant, Id128::generate()};
    const SocialEnvironmentKey other_tenant{TenantId::generate(), community.environment};
    const SocialAccountKey bilibili{"bilibili", Id128::generate()};
    const SocialAccountKey qq{"qq", bilibili.account};
    const SocialAccountKey other_qq{"qq", Id128::generate()};
    const auto first_message = EventId::generate();
    const auto link_evidence = EventId::generate();
    const auto later_message = EventId::generate();
    SqliteSocialDirectoryOptions options;
    options.path = fixture.root / "social-accounts.db";
    options.max_accounts = 4;
    auto opened = SqliteSocialDirectory::open(fixture.executor, options);
    MIRA_CHECK(opened);
    auto directory = std::move(opened).value();

    MIRA_CHECK(!directory->resolve_account(community, bilibili).value());
    MIRA_CHECK(!directory->observe_account(community, {"QQ", qq.account}, first_message));
    MIRA_CHECK(!directory->observe_account(community, qq, {}));
    auto observed = fixture.executor.submit_auto(
        [&] { return directory->observe_account(community, bilibili, first_message); });
    const auto first = directory->observe_account(community, bilibili, first_message);
    const auto concurrent = observed.get();
    MIRA_CHECK(first && concurrent && first.value().object == concurrent.value().object);
    const auto person = first.value().object;
    MIRA_CHECK(first.value().source_event == first_message && first.value().object_revision == 1);
    MIRA_CHECK(directory->read(person).value()->aliases.empty());
    MIRA_CHECK(!directory->resolve_account(community, qq).value());
    MIRA_CHECK(!directory->resolve_account(other_tenant, bilibili).value());
    MIRA_CHECK(!directory->observe_account(other_room, qq, link_evidence, person));
    const auto missing = directory->observe_account(community, qq, link_evidence,
                                                    SocialObjectKey{community, Id128::generate()});
    MIRA_CHECK(!missing && missing.error().code == ErrorCode::NotFound);
    MIRA_CHECK(directory->observe_account(community, qq, link_evidence, person).value().object ==
               person);

    const auto other = directory->observe_account(community, other_qq, first_message);
    MIRA_CHECK(other && other.value().object != person);
    MIRA_CHECK(directory->activate(person, {2, {"同名"}}));
    MIRA_CHECK(directory->activate(other.value().object, {2, {"同名"}}));
    MIRA_CHECK(directory->resolve(community, "同名").value().resolution ==
               SocialAliasResolution::Ambiguous);
    MIRA_CHECK(directory->resolve_account(community, qq).value()->object == person);
    MIRA_CHECK(directory->resolve_account(community, other_qq).value()->object ==
               other.value().object);
    const auto conflict = directory->observe_account(community, other_qq, link_evidence, person);
    MIRA_CHECK(!conflict && conflict.error().code == ErrorCode::AlreadyExists);
    const auto separated = directory->observe_account(other_room, qq, first_message);
    MIRA_CHECK(separated && separated.value().object != person);
    const auto limit = directory->observe_account(other_tenant, qq, first_message);
    MIRA_CHECK(!limit && limit.error().code == ErrorCode::ResourceExhausted);
    MIRA_CHECK(directory->close());
    directory.reset();

    opened = SqliteSocialDirectory::open(fixture.executor, options);
    MIRA_CHECK(opened);
    directory = std::move(opened).value();
    const auto replay = directory->observe_account(community, qq, later_message);
    MIRA_CHECK(replay && replay.value().object == person && replay.value().object_revision == 2);
    MIRA_CHECK(replay.value().source_event == link_evidence);
    MIRA_CHECK(directory->erase_object(person));
    const auto erased = directory->resolve_account(community, bilibili);
    MIRA_CHECK(!erased && erased.error().code == ErrorCode::PermissionDenied);
    MIRA_CHECK(!directory->observe_account(community, qq, later_message));
    MIRA_CHECK(directory->resolve_account(other_room, qq).value()->object ==
               separated.value().object);
    MIRA_CHECK(directory->resolve_account(community, other_qq).value());
    MIRA_CHECK(directory->erase_environment(other_room));
    MIRA_CHECK(!directory->resolve_account(other_room, qq).value());
    MIRA_CHECK(!directory->observe_account(other_room, qq, later_message));
    MIRA_CHECK(directory->close());
    directory.reset();

    opened = SqliteSocialDirectory::open(fixture.executor, options);
    MIRA_CHECK(opened);
    directory = std::move(opened).value();
    const auto late = directory->observe_account(community, qq, link_evidence);
    MIRA_CHECK(!late && late.error().code == ErrorCode::PermissionDenied);
    MIRA_CHECK(directory->observe_account(other_tenant, qq, later_message));
    return 0;
}

int messages_keep_scoped_speaker_evidence() {
    MemoryAgentFixture fixture;
    const auto session = SessionId::generate();
    const SocialEnvironmentKey environment{fixture.principal.tenant_id, Id128::generate()};
    const SocialEnvironmentKey other{environment.tenant, Id128::generate()};
    const SocialAccountKey qq{"qq", Id128::generate()};
    const SocialAccountKey bilibili{"bilibili", Id128::generate()};
    const SocialAccountKey other_speaker{"qq", Id128::generate()};
    const SocialAccountKey fresh{"qq", Id128::generate()};
    SqliteSocialDirectoryOptions options;
    options.path = fixture.root / "social-messages.db";
    options.max_messages = 4;
    auto opened = SqliteSocialDirectory::open(fixture.executor, options);
    MIRA_CHECK(opened);
    auto directory = std::move(opened).value();
    const auto append = [&](IEventStore &store, EventId id,
                            std::string body) -> Result<SocialMessageLocator> {
        AppendRequest event;
        event.event_id = id;
        event.session_id = session;
        event.runtime_id = fixture.runtime;
        event.payload = {"mira.social.message.received.v1", std::move(body), EventClass::State};
        const auto saved = store.append(event);
        if (!saved)
            return saved.error();
        return SocialMessageLocator{session, saved.value().session_sequence,
                                    saved.value().event_id};
    };
    auto &events = *fixture.events;
    const auto first = append(events, EventId::generate(), "a message");
    const auto second = append(events, EventId::generate(), "same speaker, another platform");
    const auto third = append(events, EventId::generate(), "another speaker");
    const auto fourth = append(events, EventId::generate(), "capacity check");
    MIRA_CHECK(first && second && third && fourth);
    auto wrong = first.value();
    wrong.event = EventId::generate();
    const auto mismatch = directory->index_message(environment, qq, wrong, events);
    MIRA_CHECK(!mismatch && mismatch.error().code == ErrorCode::DataLoss);
    MIRA_CHECK(!directory->resolve_account(environment, qq).value());

    const auto observed = directory->index_message(environment, qq, first.value(), events);
    MIRA_CHECK(observed && observed.value().source == "qq");
    const auto person = observed.value().speaker;
    const auto known = directory->resolve_account(environment, qq);
    MIRA_CHECK(known && known.value() && known.value()->source_event == first.value().event);
    MIRA_CHECK(directory->observe_account(environment, bilibili, first.value().event, person));
    const auto cross = directory->index_message(environment, bilibili, second.value(), events);
    MIRA_CHECK(cross && cross.value().speaker == person && cross.value().source == "bilibili");
    MIRA_CHECK(cross.value().account_digest != observed.value().account_digest);
    const auto different =
        directory->index_message(environment, other_speaker, third.value(), events);
    MIRA_CHECK(different && different.value().speaker != person);
    MIRA_CHECK(directory->activate(person, {2, {"同名", "陈工"}}));
    MIRA_CHECK(directory->activate(different.value().speaker, {2, {"同名"}}));
    const std::vector<SocialMentionReference> mentions{
        bilibili, first.value(), std::string{"同名"},  std::string{"陈工"},
        fresh,    wrong,         std::string{"未建档"}};
    const auto participants =
        directory->resolve_message_participants(environment, third.value(), mentions, 1);
    MIRA_CHECK(participants && participants.value().speaker == different.value());
    const auto &resolved = participants.value().mentions;
    MIRA_CHECK(resolved.size() == mentions.size());
    const auto *tagged = std::get_if<SocialAccountBinding>(&resolved.at(0));
    MIRA_CHECK(tagged && tagged->object == person && tagged->object_revision == 2 &&
               tagged->source_event == first.value().event);
    const auto *quoted = std::get_if<SocialMessageEvidence>(&resolved.at(1));
    MIRA_CHECK(quoted && *quoted == observed.value());
    const auto *ambiguous = std::get_if<SocialAliasResult>(&resolved.at(2));
    MIRA_CHECK(ambiguous && ambiguous->resolution == SocialAliasResolution::Ambiguous &&
               ambiguous->truncated && ambiguous->matches.size() == 1);
    const auto *unique = std::get_if<SocialAliasResult>(&resolved.at(3));
    MIRA_CHECK(unique && unique->resolution == SocialAliasResolution::Unique &&
               unique->matches.front().key == person);
    MIRA_CHECK(std::holds_alternative<std::monostate>(resolved.at(4)) &&
               std::holds_alternative<std::monostate>(resolved.at(5)));
    const auto *unknown = std::get_if<SocialAliasResult>(&resolved.at(6));
    MIRA_CHECK(unknown && unknown->resolution == SocialAliasResolution::Missing);
    MIRA_CHECK(!directory->resolve_account(environment, fresh).value());
    const auto isolated = directory->resolve_message_participants(other, third.value(), mentions);
    MIRA_CHECK(!isolated && isolated.error().code == ErrorCode::NotFound);
    auto external = first.value();
    external.session = SessionId::generate();
    const SocialMentionReference external_quote{external};
    const auto invalid_quote =
        directory->resolve_message_participants(environment, third.value(), {&external_quote, 1});
    MIRA_CHECK(!invalid_quote && invalid_quote.error().code == ErrorCode::InvalidArgument);
    const SocialMentionReference self_quote{third.value()};
    MIRA_CHECK(
        !directory->resolve_message_participants(environment, third.value(), {&self_quote, 1}));
    const std::vector<SocialMentionReference> too_many(17, bilibili);
    MIRA_CHECK(!directory->resolve_message_participants(environment, third.value(), too_many));
    MemoryEventStore occupied;
    const auto same_position =
        append(occupied, EventId::generate(), "another event at position one");
    MIRA_CHECK(same_position);
    const auto conflict =
        directory->index_message(environment, fresh, same_position.value(), occupied);
    MIRA_CHECK(!conflict && conflict.error().code == ErrorCode::AlreadyExists);
    MIRA_CHECK(!directory->resolve_account(environment, fresh).value());
    MIRA_CHECK(directory->read_message_evidence(other, session, 0, 4).value().evidence.empty());
    MIRA_CHECK(directory->read_message_evidence(environment, SessionId::generate(), 0, 4)
                   .value()
                   .evidence.empty());
    MIRA_CHECK(directory->index_message(other, qq, first.value(), events));

    const auto limited = directory->read_message_evidence(environment, session, 0, 3, 2);
    MIRA_CHECK(limited && limited.value().has_more && limited.value().evidence.size() == 2);
    MIRA_CHECK(limited.value().evidence.at(0) == observed.value() &&
               limited.value().evidence.at(1) == cross.value());
    const auto tail = directory->read_message_evidence(environment, session, 2, 3, 2);
    MIRA_CHECK(tail && !tail.value().has_more && tail.value().evidence.size() == 1);
    MIRA_CHECK(tail.value().evidence.front() == different.value());
    const auto over = directory->index_message(environment, fresh, fourth.value(), events);
    MIRA_CHECK(!over && over.error().code == ErrorCode::ResourceExhausted);
    MIRA_CHECK(!directory->resolve_account(environment, fresh).value());

    const auto different_sender =
        directory->index_message(environment, fresh, first.value(), events);
    MIRA_CHECK(!different_sender && different_sender.error().code == ErrorCode::AlreadyExists);
    MemoryEventStore alternate;
    const auto changed = append(alternate, first.value().event, "changed body");
    MIRA_CHECK(changed && changed.value() == first.value());
    const auto different_body =
        directory->index_message(environment, qq, changed.value(), alternate);
    MIRA_CHECK(!different_body && different_body.error().code == ErrorCode::AlreadyExists);
    MIRA_CHECK(directory->close());
    directory.reset();

    opened = SqliteSocialDirectory::open(fixture.executor, options);
    MIRA_CHECK(opened);
    directory = std::move(opened).value();
    fixture.events.reset();
    FileEventStore reopened(fixture.root / "events");
    const auto replay = directory->index_message(environment, qq, first.value(), reopened);
    MIRA_CHECK(replay && replay.value() == observed.value());
    MIRA_CHECK(directory->erase_object(person));
    const auto after_erasure = directory->read_message_evidence(environment, session, 0, 4);
    MIRA_CHECK(after_erasure && after_erasure.value().evidence.size() == 1 &&
               after_erasure.value().evidence.front() == different.value());
    const auto surviving =
        directory->resolve_message_participants(environment, third.value(), mentions);
    MIRA_CHECK(surviving && surviving.value().speaker == different.value());
    MIRA_CHECK(std::holds_alternative<std::monostate>(surviving.value().mentions.at(0)) &&
               std::holds_alternative<std::monostate>(surviving.value().mentions.at(1)));
    const auto *remaining = std::get_if<SocialAliasResult>(&surviving.value().mentions.at(2));
    MIRA_CHECK(remaining && remaining->resolution == SocialAliasResolution::Unique &&
               remaining->matches.front().key == different.value().speaker);
    const auto retired = directory->resolve_message_participants(environment, first.value(), {});
    MIRA_CHECK(!retired && retired.error().code == ErrorCode::PermissionDenied);
    const auto replay_as_other =
        directory->index_message(environment, fresh, first.value(), reopened);
    MIRA_CHECK(!replay_as_other && replay_as_other.error().code == ErrorCode::PermissionDenied);
    MIRA_CHECK(directory->read_message_evidence(other, session, 0, 4).value().evidence.size() == 1);
    MIRA_CHECK(directory->erase_environment(other));
    MIRA_CHECK(directory->read_message_evidence(other, session, 0, 4).value().evidence.empty());
    MIRA_CHECK(directory->index_message(environment, fresh, fourth.value(), reopened));
    return 0;
}
int received_dialog_is_indexed_before_memory_selection() {
    MemoryAgentFixture fixture;
    const SocialEnvironmentKey room{fixture.principal.tenant_id, Id128::generate()};
    const SocialAccountKey sender{"host-local", Id128::generate()};
    const SocialAccountKey other{"host-local", Id128::generate()};
    auto opened =
        SqliteSocialDirectory::open(fixture.executor, {.path = fixture.root / "received.db"});
    MIRA_CHECK(opened);
    auto directory = std::move(opened).value();
    auto context = make_control_context();
    context.session = SessionId::generate();
    context.task = TaskId::generate();
    const auto event = EventId::generate();
    const auto admit = [&](const OperationContext &turn, EventId source,
                           const SocialAccountKey &account, std::string_view text) {
        return fixture.executor
            .submit_auto([&] {
                return directory->index_received_message(*fixture.events, fixture.runtime, source,
                                                         room, account, text, turn);
            })
            .get();
    };
    const auto first = admit(context, event, sender, "The lab opened at 9.");
    MIRA_CHECK(first && first.value().message.event == event &&
               first.value().source == "host-local");
    EventSliceQuery query;
    query.session_id = context.session;
    const auto proof = fixture.events->read_slice(query);
    MIRA_CHECK(proof && proof.value().events.size() == 1);
    const auto &source = proof.value().events.front();
    MIRA_CHECK(source.task_id == context.task && source.event_id == event &&
               source.integrity == first.value().event_integrity &&
               source.payload.type == kSocialMessageTextEvent &&
               source.payload.data == "The lab opened at 9.");
    MIRA_CHECK(admit(context, event, sender, "The lab opened at 9.").value() == first.value());
    MIRA_CHECK(!admit(context, event, other, "The lab opened at 9."));

    context.session = SessionId::generate();
    context.task = TaskId::generate();
    const auto second = admit(context, EventId::generate(), sender, "I prefer German.");
    MIRA_CHECK(second && second.value().speaker == first.value().speaker);
    const auto third = admit(context, EventId::generate(), other, "Good morning.");
    MIRA_CHECK(third && third.value().speaker != first.value().speaker);
    const auto page =
        directory->read_message_evidence(room, context.session, 0, third.value().message.sequence);
    MIRA_CHECK(page && page.value().evidence == std::vector({second.value(), third.value()}));
    const auto cancelled_event = EventId::generate();
    context.cancellation_requested = [] { return true; };
    const auto cancelled = admit(context, cancelled_event, sender, "Cancelled turn.");
    MIRA_CHECK(!cancelled && cancelled.error().code == ErrorCode::Cancelled);
    query.session_id = context.session;
    const auto unchanged = fixture.events->read_slice(query);
    MIRA_CHECK(unchanged && unchanged.value().events.size() == 2);
    return 0;
}

} // namespace

int main() {
    if (const auto result = scoped_identity_and_revision_resolution(); result != 0)
        return result;
    if (const auto result = failed_erasure_fences_until_host_retry(); result != 0)
        return result;
    if (const auto result = source_accounts_survive_reopen_and_respect_erasure(); result != 0)
        return result;
    if (const auto result = messages_keep_scoped_speaker_evidence(); result != 0)
        return result;
    return received_dialog_is_indexed_before_memory_selection();
}

#pragma once

namespace mira::storage::social_schema {
inline constexpr const char *kErasureSchema =
    "CREATE TABLE social_erasure_pending(slot INTEGER PRIMARY KEY CHECK(slot=1),"
    " tenant TEXT NOT NULL, environment TEXT NOT NULL, object TEXT);";
inline constexpr const char *kAccountsSchema =
    "CREATE TABLE social_accounts(scope TEXT NOT NULL,account_key TEXT NOT NULL,"
    " object TEXT,source_event TEXT,CHECK((object IS NULL)=(source_event IS NULL)),"
    " PRIMARY KEY(scope,account_key));"
    "CREATE INDEX social_accounts_by_object ON social_accounts(scope,object)"
    " WHERE object IS NOT NULL;";
inline constexpr const char *kMessagesSchema =
    "CREATE TABLE social_messages(scope TEXT NOT NULL,event_key TEXT NOT NULL,"
    " session TEXT,sequence INTEGER,event TEXT,object TEXT,source TEXT,account_key TEXT,integrity "
    "TEXT,"
    " CHECK((object IS NULL)=(session IS NULL) AND (object IS NULL)=(sequence IS NULL)"
    " AND (object IS NULL)=(event IS NULL) AND (object IS NULL)=(source IS NULL)"
    " AND (object IS NULL)=(account_key IS NULL) AND (object IS NULL)=(integrity IS NULL)"
    " AND (sequence IS NULL OR sequence>0)),"
    " PRIMARY KEY(scope,event_key),UNIQUE(scope,session,sequence));"
    "CREATE INDEX social_messages_by_object ON social_messages(scope,object)"
    " WHERE object IS NOT NULL;";
inline constexpr const char *kSchema =
    "CREATE TABLE store_meta(key TEXT PRIMARY KEY,value TEXT NOT NULL);"
    "CREATE TABLE social_environments(scope TEXT PRIMARY KEY,erased INTEGER NOT NULL"
    " CHECK(erased IN (0,1)));"
    "CREATE TABLE social_objects(scope TEXT NOT NULL,object TEXT NOT NULL,"
    " revision INTEGER NOT NULL CHECK(revision>=0),PRIMARY KEY(scope,object));"
    "CREATE TABLE social_aliases(scope TEXT NOT NULL,name_key TEXT NOT NULL,"
    " object TEXT NOT NULL,display TEXT NOT NULL,PRIMARY KEY(scope,name_key,object));"
    "CREATE INDEX social_aliases_by_object ON social_aliases(scope,object,name_key);";
} // namespace mira::storage::social_schema

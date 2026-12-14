// The two-store procedure test races independent connections on purpose. SQLite
// publishes two WAL headers in reverse order and validates both copies on read
// (sqlite3.c, tag-20200519-1). GCC TSAN intercepts the memcpy even in the
// uninstrumented amalgamation. Limit the exception to that writer in this test.
extern "C" const char *__tsan_default_suppressions() { return "race:walIndexWriteHdr\n"; }

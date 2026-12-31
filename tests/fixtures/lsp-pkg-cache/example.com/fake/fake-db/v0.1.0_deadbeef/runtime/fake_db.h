/* Runtime header of the fake package (LSP package tests, #813). */
#ifndef FAKE_DB_H
#define FAKE_DB_H
typedef struct { int x; } AmalgameFakeDb;

static inline AmalgameFakeDb* Amalgame_Fake_Db_FakeDb_Open(i64 port) {
    (void) port;
    return NULL;
}

static inline code_string Amalgame_Fake_Db_FakeDb_Query(AmalgameFakeDb* db, code_string sql) {
    (void) db;
    return sql;
}

#include "fake_db_rows.h"
#endif

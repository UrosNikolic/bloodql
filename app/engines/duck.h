// DuckDB, whose engine is a library of its own. It is loaded when the first file of it is opened, so the app is no larger
// and no slower to start for everybody else.
#pragma once
#include "engine.h"
#include "pack.h"

// The part of its C interface that is used here, written out so that building needs no header of theirs.
typedef struct { uint64_t columns, rows, changed; void *data, *error, *internal; } DuckResult;
typedef union { struct { uint32_t length; char inlined[12]; } small; struct { uint32_t length; char prefix[4]; char *at; } large; } DuckText;
typedef struct { uint64_t low; int64_t high; } DuckHuge;
typedef struct { int32_t months, days; int64_t micros; } DuckSpan;
typedef struct { uint64_t offset, length; } DuckList;
typedef struct { double percentage; uint64_t done, all; } DuckProgress;

enum { DUCK_SELECT = 1, DUCK_EXPLAIN = 4, DUCK_PREPARE = 6, DUCK_CREATE = 7, DUCK_TRANSACTION = 10, DUCK_PRAGMA = 17, DUCK_CALL = 19, DUCK_SET = 20,
       DUCK_LOAD = 21, DUCK_ATTACH = 25, DUCK_DETACH = 26, DUCK_MULTI = 27 };
enum { DUCK_BOOLEAN = 1, DUCK_TINYINT, DUCK_SMALLINT, DUCK_INTEGER, DUCK_BIGINT, DUCK_UTINYINT, DUCK_USMALLINT, DUCK_UINTEGER, DUCK_UBIGINT, DUCK_FLOAT,
       DUCK_DOUBLE, DUCK_TIMESTAMP, DUCK_DATE, DUCK_TIME, DUCK_INTERVAL, DUCK_HUGEINT, DUCK_VARCHAR, DUCK_BLOB, DUCK_DECIMAL, DUCK_TIMESTAMP_S,
       DUCK_TIMESTAMP_MS, DUCK_TIMESTAMP_NS, DUCK_ENUM, DUCK_LIST, DUCK_STRUCT, DUCK_MAP, DUCK_UUID, DUCK_UNION, DUCK_BIT, DUCK_TIME_TZ,
       DUCK_TIMESTAMP_TZ, DUCK_UHUGEINT, DUCK_ARRAY, DUCK_ANY, DUCK_BIGNUM, DUCK_NULL, DUCK_TIME_NS = 39, DUCK_GEOMETRY, DUCK_VARIANT, DUCK_TIMESTAMP_TZ_NS };

#define DUCK(F) \
    F(const char *, duckdb_library_version, (void)) \
    F(int, duckdb_appender_create_ext, (void *, const char *, const char *, const char *, void **)) \
    F(const char *, duckdb_appender_error, (void *)) \
    F(int, duckdb_appender_close, (void *)) \
    F(int, duckdb_appender_destroy, (void **)) \
    F(int, duckdb_append_data_chunk, (void *, void *)) \
    F(void *, duckdb_create_logical_type, (int)) \
    F(void *, duckdb_create_data_chunk, (void **, uint64_t)) \
    F(void, duckdb_data_chunk_reset, (void *)) \
    F(void, duckdb_data_chunk_set_size, (void *, uint64_t)) \
    F(void, duckdb_vector_ensure_validity_writable, (void *)) \
    F(void, duckdb_validity_set_row_invalid, (uint64_t *, uint64_t)) \
    F(void, duckdb_vector_assign_string_element_len, (void *, uint64_t, const char *, uint64_t)) \
    F(int, duckdb_create_config, (void **)) \
    F(int, duckdb_set_config, (void *, const char *, const char *)) \
    F(void, duckdb_destroy_config, (void **)) \
    F(int, duckdb_open_ext, (const char *, void **, void *, char **)) \
    F(void, duckdb_close, (void **)) \
    F(int, duckdb_connect, (void *, void **)) \
    F(void, duckdb_disconnect, (void **)) \
    F(void, duckdb_interrupt, (void *)) \
    F(DuckProgress, duckdb_query_progress, (void *)) \
    F(void, duckdb_free, (void *)) \
    F(int, duckdb_query, (void *, const char *, DuckResult *)) \
    F(uint64_t, duckdb_extract_statements, (void *, const char *, void **)) \
    F(const char *, duckdb_extract_statements_error, (void *)) \
    F(void, duckdb_destroy_extracted, (void **)) \
    F(int, duckdb_prepare_extracted_statement, (void *, void *, uint64_t, void **)) \
    F(int, duckdb_prepare, (void *, const char *, void **)) \
    F(const char *, duckdb_prepare_error, (void *)) \
    F(void, duckdb_destroy_prepare, (void **)) \
    F(int, duckdb_prepared_statement_type, (void *)) \
    F(int, duckdb_bind_varchar_length, (void *, uint64_t, const char *, uint64_t)) \
    F(int, duckdb_bind_null, (void *, uint64_t)) \
    F(int, duckdb_execute_prepared, (void *, DuckResult *)) \
    F(const char *, duckdb_result_error, (DuckResult *)) \
    F(void, duckdb_destroy_result, (DuckResult *)) \
    F(uint64_t, duckdb_column_count, (DuckResult *)) \
    F(const char *, duckdb_column_name, (DuckResult *, uint64_t)) \
    F(void *, duckdb_column_logical_type, (DuckResult *, uint64_t)) \
    F(uint64_t, duckdb_rows_changed, (DuckResult *)) \
    F(int, duckdb_result_return_type, (DuckResult)) \
    F(void *, duckdb_fetch_chunk, (DuckResult)) \
    F(uint64_t, duckdb_data_chunk_get_size, (void *)) \
    F(void *, duckdb_data_chunk_get_vector, (void *, uint64_t)) \
    F(void, duckdb_destroy_data_chunk, (void **)) \
    F(void *, duckdb_vector_get_data, (void *)) \
    F(uint64_t *, duckdb_vector_get_validity, (void *)) \
    F(void *, duckdb_list_vector_get_child, (void *)) \
    F(void *, duckdb_struct_vector_get_child, (void *, uint64_t)) \
    F(void *, duckdb_array_vector_get_child, (void *)) \
    F(int, duckdb_get_type_id, (void *)) \
    F(char *, duckdb_logical_type_get_alias, (void *)) \
    F(void, duckdb_destroy_logical_type, (void **)) \
    F(uint8_t, duckdb_decimal_width, (void *)) \
    F(uint8_t, duckdb_decimal_scale, (void *)) \
    F(int, duckdb_decimal_internal_type, (void *)) \
    F(int, duckdb_enum_internal_type, (void *)) \
    F(uint32_t, duckdb_enum_dictionary_size, (void *)) \
    F(char *, duckdb_enum_dictionary_value, (void *, uint64_t)) \
    F(void *, duckdb_list_type_child_type, (void *)) \
    F(void *, duckdb_array_type_child_type, (void *)) \
    F(uint64_t, duckdb_array_type_array_size, (void *)) \
    F(void *, duckdb_map_type_key_type, (void *)) \
    F(void *, duckdb_map_type_value_type, (void *)) \
    F(uint64_t, duckdb_struct_type_child_count, (void *)) \
    F(char *, duckdb_struct_type_child_name, (void *, uint64_t)) \
    F(void *, duckdb_struct_type_child_type, (void *, uint64_t)) \
    F(uint64_t, duckdb_union_type_member_count, (void *)) \
    F(char *, duckdb_union_type_member_name, (void *, uint64_t)) \
    F(void *, duckdb_union_type_member_type, (void *, uint64_t))

// These are missing in some versions, so each one is asked for before it is used.
#define DUCK_MAYBE(F) \
    F(int, duckdb_execute_prepared_streaming, (void *, DuckResult *)) \
    F(uint64_t, duckdb_prepared_statement_column_count, (void *)) \
    F(const char *, duckdb_prepared_statement_column_name, (void *, uint64_t)) \
    F(void *, duckdb_prepared_statement_column_logical_type, (void *, uint64_t))

#define DUCK_DECLARE(out, name, in) extern out (*name) in;
DUCK(DUCK_DECLARE)
DUCK_MAYBE(DUCK_DECLARE)

// Finds the library and loads it. False with the reason in `r` when there is none.
bool duck_library(Result *r);
// Says where the engine that BloodQL fetched lies.
void bql_duck_home(const uint8_t *text, uint64_t len);

// What a type is made of, with its values of this moment beside it, so that reading a value asks for nothing again.
typedef struct Shape {
    int id, inner, scale;
    // The parts of a nested type, or the words of an enum.
    uint32_t count;
    struct Shape *parts;
    char **names;
    // How many values a list of fixed length has.
    uint64_t size;
    bool json;
    const void *data;
    const uint64_t *valid;
} Shape;

// Reads a type and lets go of it.
void shape_of(Shape *out, void *type);
void shape_free(Shape *s);
// How SQL writes it, in small letters.
void shape_name(const Shape *s, Buf *out);
// DuckDB has to make a text of it, because nothing here can.
bool shape_foreign(const Shape *s);
// Looks at the next piece of an answer.
void shape_look(Shape *s, void *vector);
bool shape_null(const Shape *s, uint64_t row);
// The text of one value that is there. A nested one is JSON. `here` says that times with a zone are shown in the zone of this computer.
void shape_text(const Shape *s, uint64_t row, bool here, Buf *out);
bool shape_number(const Shape *s);

// ---- the file

// How a session wants the file. Many programs may read it at the same time, and only one may write.
typedef enum { DUCK_SHUT, DUCK_READS, DUCK_GUARDED, DUCK_WRITES } DuckWay;

typedef struct DuckFile DuckFile;
typedef struct Duck {
    Session *s;
    DuckFile *file;
    void *con;
    // Something would be lost if the file was let go now, which is an open transaction, or what was `left` in the connection,
    // such as a temporary table.
    bool holds, left, working;
    struct Duck *next;
} Duck;

// One per file in the whole app. Opening it twice, or only reading its first bytes, would take the lock off it for good.
Duck *duck_join(Session *s);
void duck_leave(Duck *d);
// Opens the file when it is not open that way, waits for others when it has to, and gives this session a connection.
bool duck_begin(Duck *d, DuckWay way, Result *r);
// The work is over. A file that nobody needs is let go soon after, so that other programs can have it.
void duck_done(Duck *d);
void duck_stop(Duck *d);
// Whether this is a DuckDB file. One that is open here is not touched for it.
uint32_t bql_duck_is(const uint8_t *text, uint64_t len);
// Copies the whole file, while nobody can change it.
bool duck_save(Duck *d, const char *to, Result *r);
// Puts another file in its place. Gives the name that the old one has from now on, or null.
char *duck_replace(Duck *d, const char *from, Result *r);
// One statement of a request, with the file open for it already.
bool duck_one(Session *s, Request *q, const Statement *st, Result *r);
// Takes over what DuckDB says about a mistake in `sql`, which can be null.
void duck_failure(Result *r, const char *why, const char *sql);

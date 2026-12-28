#include "bak.h"
#include "pack.h"

#include <ctype.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>

// Where the columns are that `restore headeronly` and `restore filelistonly` answer with.
enum { SET_KIND = 2, SET_PLACE = 5, SET_DATABASE = 9, SET_MADE = 18, SET_MAJOR = 25, SET_MINOR = 26, SET_BUILD = 27, FILE_NAME = 0, FILE_KIND = 2 };

static bool tell(Session *s, const char *sql, Result *r) {
    Request q = { .statements = 1, .list = &(Statement){ .sql = sql, .expected = -1 } };
    s->engine->run(s, &q, r);
    return r->status == BQL_OK;
}

static void say(Buf *b, const char *text) { buf_add(b, text, strlen(text)); }

static void quoted(Buf *b, const char *text) {
    say(b, "N'");
    for (const char *p = text; *p; p++) buf_add(b, *p == '\'' ? "''" : p, *p == '\'' ? 2 : 1);
    say(b, "'");
}

static void named(Buf *b, const char *name) {
    say(b, "[");
    for (const char *p = name; *p; p++) buf_add(b, *p == ']' ? "]]" : p, *p == ']' ? 2 : 1);
    say(b, "]");
}

// A name goes into the folder that the server has for backups, and an address into the storage it leads to.
static void device(Buf *b, const char *path) {
    say(b, !strncasecmp(path, "https://", 8) || !strncasecmp(path, "s3://", 5) ? "url = " : "disk = ");
    quoted(b, path);
}

static bool go(Session *s, Buf *sql, Result *r) {
    buf_add(sql, "", 1);
    bool ok = tell(s, sql->data, r);
    sql->len = 0;
    return ok;
}

static char *cell(const Result *r, uint64_t row, uint32_t column) {
    size_t n = 0;
    const char *p = row < r->rows && column < r->columns ? result_cell(r, row, column, &n) : NULL;
    char *out = p ? strndup(p, n) : copy_text("");
    if (!out) abort();
    return out;
}

static const char *value(const Statement *st, uint32_t i) { return i < st->params && st->values[i] ? st->values[i] : ""; }

// One value of a question that has only one. The caller frees it.
static char *one(Session *s, Buf *sql, Result *why) {
    Result *r = result_new();
    char *out = NULL;
    if (go(s, sql, r)) out = cell(r, 0, 0);
    else result_fail(why, r->status, r->error);
    result_drop(r);
    return out;
}

// The newest whole backup in a file, which may have many. What it says about itself stays in `sets`.
static bool newest(Session *s, const char *path, Result *sets, uint64_t *which, Result *r) {
    Buf sql = { 0 };
    say(&sql, "restore headeronly from ");
    device(&sql, path);
    bool ok = go(s, &sql, sets), found = false;
    free(sql.data);
    if (!ok) { result_fail(r, sets->status, sets->error); return false; }
    for (uint64_t i = 0; i < sets->rows; i++) {
        char *kind = cell(sets, i, SET_KIND);
        if (!strcmp(kind, "1")) { *which = i; found = true; }
        free(kind);
    }
    if (!found) { result_fail(r, BQL_ERROR, "There is no whole backup of a database in this file."); return false; }
    sql = (Buf){ 0 };
    say(&sql, "select convert(varchar(9), serverproperty('ProductMajorVersion'))");
    char *mine = one(s, &sql, r), *theirs = cell(sets, *which, SET_MAJOR), text[200];
    free(sql.data);
    ok = mine != NULL;
    if (ok && atoi(mine) && atoi(theirs) > atoi(mine)) {
        snprintf(text, sizeof text, "This backup is of SQL Server %.9s, and this server is %.9s. An older server cannot read what a newer one wrote.", theirs, mine);
        result_fail(r, BQL_ERROR, text);
        ok = false;
    }
    free(mine);
    free(theirs);
    return ok;
}

static void look(Session *s, const char *path, Result *r) {
    Result *sets = result_new();
    uint64_t i = 0;
    if (newest(s, path, sets, &i, r)) {
        char *database = cell(sets, i, SET_DATABASE), *made = cell(sets, i, SET_MADE), *major = cell(sets, i, SET_MAJOR), *minor = cell(sets, i, SET_MINOR), *build = cell(sets, i, SET_BUILD), version[64];
        snprintf(version, sizeof version, "%.9s.%.9s.%.9s", major, minor, build);
        const char *all[] = { "server", database, version, "", made, "yes", "", "" };
        result_columns(r, 8);
        for (int k = 0; k < 8; k++) result_value(r, all[k], strlen(all[k]), false);
        r->rows = 1;
        free(database); free(made); free(major); free(minor); free(build);
    }
    result_drop(sets);
}

// The whole backups that are in one file each. A file in the folder for backups is called by its name alone. The server
// remembers those of many years, most of them long gone, so a file on its own disks has to be there still. One on another
// computer or in a cloud is not asked for, because that could take a minute each. Servers before 2017 cannot tell.
static void list(Session *s, Result *r) {
    static const char *LIST =
        "with b as (select f.physical_device_name as path, s.backup_finish_date as made, s.time_zone as zone, isnull(s.compressed_backup_size, s.backup_size) as size, "
        "row_number() over (partition by f.physical_device_name order by s.backup_set_id desc) as n "
        "from msdb.dbo.backupset s join msdb.dbo.backupmediafamily f on f.media_set_id = s.media_set_id and f.device_type in (2, 9) "
        "where s.type = 'D' and s.is_snapshot = 0 and not exists (select * from msdb.dbo.backupmediafamily o where o.media_set_id = s.media_set_id and o.family_sequence_number > 1)), "
        "newest as (select top (3000) * from b where n = 1 order by made desc), d as (select convert(nvarchar(4000), serverproperty('InstanceDefaultBackupPath')) as folder) "
        "select top (300) case when left(b.path, len(d.folder) + 1) in (d.folder + N'/', d.folder + N'\\') and charindex(N'/', b.path, len(d.folder) + 2) = 0 and charindex(N'\\', b.path, len(d.folder) + 2) = 0 "
        "then substring(b.path, len(d.folder) + 2, 4000) else b.path end, "
        "datediff(second, '2000-01-01', dateadd(minute, case when b.zone between -48 and 56 then -15 * b.zone else datediff(minute, getdate(), getutcdate()) end, b.made)) + convert(bigint, 946684800), convert(varchar(20), b.size) "
        "from newest b cross join d where %s order by b.made desc";
    Buf sql = { 0 };
    for (int known = 1; known >= 0; known--) {
        const char *rest = strstr(LIST, "%s");
        buf_add(&sql, LIST, (size_t)(rest - LIST));
        say(&sql, known ? "case when b.path like N'/%' or b.path like N'[a-zA-Z]:\\%' then (select h.file_exists from sys.dm_os_file_exists(b.path) h) else 1 end = 1" : "1 = 1");
        say(&sql, rest + 2);
        if (go(s, &sql, r) || !known || !r->code || strcmp(r->code, "208")) break;
        result_forget(r);
    }
    free(sql.data);
}

// What somebody stopped has to be cleaned up all the same.
static void go_on(Session *s, Result *r) {
    pthread_mutex_lock(&s->lock);
    bool stopped = s->cancelled;
    s->cancelled = false;
    pthread_mutex_unlock(&s->lock);
    // Its last words may be that it ended abnormally, and 2022 sometimes sends only half of them.
    if (stopped && r->status == BQL_ERROR) result_fail(r, BQL_CANCELLED, "The SQL Server query was stopped.");
}

// A stop can also arrive when the work is over, and then all of it counts. `sql` asks how many of it there are.
static bool was_over(Session *s, Buf *sql, Result *r) {
    Result *why = result_new();
    char *whole = one(s, sql, why);
    bool over = whole && strcmp(whole, "0");
    free(whole);
    result_drop(why);
    if (over) result_forget(r);
    return over;
}

// What SQL Server says when somebody else has the file, or it cannot be made there. Then nothing in it is ours.
#define CANNOT_OPEN "3201"

// SQL Server takes the file of a backup that was stopped away again, but not when that happened in the moment the file began. It
// was not there before, and as long as there is no backup in it nobody can miss it.
static void clear_begun(Session *s, const char *path, const char *last, Result *r) {
    go_on(s, r);
    Buf sql = { 0 };
    if (r->status != BQL_ERROR && last) {
        say(&sql, "select convert(varchar(9), count(*)) from msdb.dbo.backupset s join msdb.dbo.backupmediafamily f on f.media_set_id = s.media_set_id where s.backup_set_id > ");
        say(&sql, last);
        say(&sql, " and f.physical_device_name = ");
        quoted(&sql, path);
        if (was_over(s, &sql, r)) { free(sql.data); return; }
    }
    // The part of the server that wrote it may only end after it said so, and 2025 then leaves an empty file once more. So it has
    // to be gone a few times in a row. A backup that can be read is never deleted, and neither is a file that is still in use,
    // because by then it can belong to somebody else.
    int gone = 0;
    bool known = true, holds = false;
    for (int turn = 0; turn < 20 && gone < 4 && known && !holds; turn++) {
        if (turn) nanosleep(&(struct timespec){ .tv_nsec = 40000000 }, NULL);
        Result *said = result_new();
        say(&sql, "select convert(varchar(9), count(*)) from sys.dm_os_file_exists(");
        quoted(&sql, path);
        say(&sql, ") where file_exists = 1");
        char *there = one(s, &sql, said);
        known = there != NULL;
        gone = known && !strcmp(there, "0") ? gone + 1 : 0;
        free(there);
        result_forget(said);
        if (known && !gone) {
            say(&sql, "restore headeronly from ");
            device(&sql, path);
            holds = go(s, &sql, said) && said->rows;
            bool busy = said->code && !strcmp(said->code, CANNOT_OPEN);
            result_forget(said);
            if (!holds && !busy) {
                say(&sql, "exec master.sys.xp_delete_files ");
                quoted(&sql, path);
                go(s, &sql, said);
            }
        }
        result_drop(said);
    }
    if (!holds && gone < 4) {
        say(&sql, r->error ? r->error : "");
        say(&sql, known ? " The unfinished file is still on the server and can be deleted there. " : " An unfinished file may be left on the server. ");
        say(&sql, path);
        buf_add(&sql, "", 1);
        result_fail(r, r->status, sql.data);
        r->written = 1;
    }
    free(sql.data);
}

static void save(Session *s, const Statement *st, Result *r) {
    const char *path = value(st, 0), *database = value(st, 1);
    Buf sql = { 0 };
    char *name = NULL;
    // The server takes these for any letters when it deletes a file, and then others would go as well.
    if (strpbrk(path, "*?") && !strstr(path, "://")) { result_fail(r, BQL_ERROR, "The name of a backup cannot have * or ? in it."); return; }
    if (*database) name = copy_text(database); else { say(&sql, "select db_name()"); name = one(s, &sql, r); }
    if (!name) { free(sql.data); return; }
    // Another backup in the same file would stay, but a file that somebody has already is not the place for a new one.
    say(&sql, "declare @seen table (there int, folder int, above int); declare @there int, @path nvarchar(4000) = ");
    quoted(&sql, path);
    say(&sql, "; if @path not like N'%[/\\]%' set @path = convert(nvarchar(4000), serverproperty('InstanceDefaultBackupPath')) + case when convert(nvarchar(4000), serverproperty('InstanceDefaultBackupPath')) like N'%\\%' then N'\\' else N'/' end + @path; "
              "if @path is not null and @path not like N'%://%' begin "
              // The old way does not tell on Linux whether the folder is there. The new one came with 2017.
              "begin try insert @seen exec sys.sp_executesql N'select convert(int, file_exists), convert(int, file_is_a_directory), convert(int, parent_directory_exists) from sys.dm_os_file_exists(@p)', N'@p nvarchar(4000)', @path end try "
              "begin catch insert @seen exec master.dbo.xp_fileexist @path end catch end; "
              // 2 when the server does not even see the folder, so nobody knows whether the file is there.
              "select @there = case when there = 1 or folder = 1 then 1 when above = 1 then 0 else 2 end from @seen; select convert(varchar(9), isnull(@there, 2)) + isnull(@path, N'')");
    char *there = one(s, &sql, r);
    if (there && *there == '1') result_fail(r, BQL_ERROR, "The server has a file with this name already. Choose another one.");
    if (r->status != BQL_OK) { free(there); free(name); free(sql.data); return; }
    // The server remembers old backups by the name of their file, also when that is gone, so only what comes after these is ours.
    say(&sql, "select convert(varchar(20), isnull(max(backup_set_id), 0)) from msdb.dbo.backupset");
    Result *unknown = result_new();
    char *last = one(s, &sql, unknown);
    result_drop(unknown);
    // It stands apart from the backups that somebody else makes, so it never breaks a row of them. Some editions do not compress.
    bool taken = false;
    for (int small = 1; small >= 0; small--) {
        say(&sql, "backup database ");
        named(&sql, name);
        say(&sql, " to ");
        device(&sql, path);
        say(&sql, small ? " with copy_only, checksum, compression, stats = 1" : " with copy_only, checksum, stats = 1");
        Result *is = result_new();
        bool ok = go(s, &sql, is);
        bool again = !ok && small && is->code && !strcmp(is->code, "1844");
        if (!ok && !again) result_fail(r, is->status, is->error);
        taken = is->code && !strcmp(is->code, CANNOT_OPEN);
        result_drop(is);
        if (!again) break;
    }
    if (taken) go_on(s, r);
    else if (r->status != BQL_OK && there && *there == '0' && there[1] && !strstr(there, "://")) clear_begun(s, there + 1, last, r);
    else if (r->status != BQL_OK && r->status != BQL_ERROR && there && *there == '2' && there[1] && !strstr(there, "://")) {
        say(&sql, r->error ? r->error : "");
        say(&sql, " An unfinished file may be left on the server. ");
        say(&sql, there + 1);
        buf_add(&sql, "", 1);
        result_fail(r, r->status, sql.data);
        sql.len = 0;
    }
    // When somebody else starts a backup into the same file at that moment, SQL Server 2025 can say that ours went well and leave
    // a file that nobody can read.
    if (r->status == BQL_OK) {
        say(&sql, "restore headeronly from ");
        device(&sql, path);
        Result *is = result_new();
        if (!go(s, &sql, is) && is->code && (!strcmp(is->code, "3241") || !strcmp(is->code, "3242")))
            result_fail(r, BQL_ERROR, "The server cannot read the backup it just made. Somebody else wrote to the same file. Make another one with a different name.");
        result_drop(is);
    }
    free(there);
    free(last);
    if (r->status == BQL_OK) {
        say(&sql, "select top (1) convert(varchar(20), isnull(compressed_backup_size, backup_size)) from msdb.dbo.backupset where database_name = ");
        quoted(&sql, name);
        say(&sql, " and type = 'D' order by backup_set_id desc");
        Result *is = result_new();
        char *size = go(s, &sql, is) ? cell(is, 0, 0) : NULL;
        r->written = size ? strtoull(size, NULL, 10) : 0;
        free(size);
        result_drop(is);
        result_columns(r, 0);
        r->affected = 0;
    }
    free(name);
    free(sql.data);
}

// Half a database that nobody can open is no use to anybody. A server that drops one leaves its files where they are, at their
// full size. So those go as well, exactly the ones it lists for a database that was made since we began, and never another.
// What may not be deleted is told.
static void sweep(Session *s, const char *to, const char *since, Result *r) {
    go_on(s, r);
    Buf sql = { 0 };
    if (r->status != BQL_ERROR) {
        say(&sql, "select convert(varchar(9), count(*)) from sys.databases where state = 0 and name = ");
        quoted(&sql, to);
        say(&sql, " and create_date >= convert(datetime, ");
        quoted(&sql, since);
        say(&sql, ", 126)");
        if (was_over(s, &sql, r)) { free(sql.data); return; }
    }
    // When the connection was lost the server may be busy with the database a while longer, and then it is asked again.
    char *left = NULL;
    for (int again = 0; !left && again < 40; again++) {
        if (again) nanosleep(&(struct timespec){ .tv_nsec = 500000000 }, NULL);
        say(&sql, "declare @db sysname = ");
        quoted(&sql, to);
        say(&sql, ", @drop nvarchar(600), @p nvarchar(260), @is int, @left nvarchar(max) = N''; declare @files table (p nvarchar(260)); "
                  "if exists (select * from sys.databases where name = @db and state = 1 and create_date >= convert(datetime, ");
        quoted(&sql, since);
        say(&sql, ", 126)) begin "
                  "insert @files select physical_name from sys.master_files where database_id = db_id(@db); "
                  "set @drop = N'drop database ' + quotename(@db); exec(@drop); "
                  "declare each_file cursor local fast_forward for select p from @files; open each_file; fetch next from each_file into @p; "
                  "while @@fetch_status = 0 begin "
                  "set @is = 1; "
                  "begin try exec sys.sp_executesql N'select @is = count(*) from sys.dm_os_file_exists(@p) where file_exists = 1', N'@p nvarchar(260), @is int output', @p, @is output end try begin catch set @is = 1 end catch; "
                  "if @is <> 0 begin try if @p like N'%[*?]%' set @is = 1 else exec @is = master.sys.xp_delete_files @p end try begin catch set @is = 1 end catch; "
                  "if isnull(@is, 1) <> 0 set @left += N', ' + @p; "
                  "fetch next from each_file into @p end end; select stuff(@left, 1, 2, N'')");
        Result *said = result_new();
        if (go(s, &sql, said)) left = cell(said, 0, 0);
        bool busy = said->code && (!strcmp(said->code, "3702") || !strcmp(said->code, "3101") || !strcmp(said->code, "5061"));
        result_drop(said);
        if (!busy) break;
    }
    // SQL Server ends the connection of somebody who does not run it and drops a database that was only half restored.
    if (!left || *left) {
        Buf text = { 0 };
        say(&text, r->error ? r->error : "");
        if (left) {
            say(&text, " Files of the half restored database are still on the server and can be deleted there. ");
            say(&text, left);
        } else {
            say(&text, " The half restored database ");
            say(&text, to);
            say(&text, " is still on the server. Somebody who runs the server can drop it.");
        }
        buf_add(&text, "", 1);
        result_fail(r, r->status, text.data);
        r->written = 1;
        free(text.data);
    }
    free(left);
    free(sql.data);
}

static void restore(Session *s, const Statement *st, Result *r) {
    const char *path = value(st, 0), *to = value(st, 1);
    Result *sets = result_new(), *files = result_new();
    Buf sql = { 0 }, plain = { 0 };
    uint64_t which = 0;
    char *place = NULL, *data = NULL, *logs = NULL, *since = NULL;
    // The files are called like the database, without what a folder cannot have in a name.
    for (const char *p = to; *p; p++) buf_add(&plain, strchr("/\\:*?\"<>|'", *p) || (unsigned char)*p < 32 ? "_" : p, 1);
    buf_add(&plain, "", 1);
    say(&sql, "select case when db_id(");
    quoted(&sql, to);
    say(&sql, ") is null then 'free' else 'taken' end");
    char *free_name = one(s, &sql, r);
    if (!free_name) goto done;
    if (strcmp(free_name, "free")) { result_fail(r, BQL_ERROR, "There is a database with this name already. SQL Server brings a backup back into a new one."); goto done; }
    if (!newest(s, path, sets, &which, r)) goto done;
    place = cell(sets, which, SET_PLACE);
    say(&sql, "restore filelistonly from ");
    device(&sql, path);
    say(&sql, " with file = ");
    say(&sql, place);
    if (!go(s, &sql, files)) { result_fail(r, files->status, files->error); goto done; }
    say(&sql, "select convert(nvarchar(4000), serverproperty('InstanceDefaultDataPath'))");
    if (!(data = one(s, &sql, r))) goto done;
    say(&sql, "select convert(nvarchar(4000), serverproperty('InstanceDefaultLogPath'))");
    if (!(logs = one(s, &sql, r))) goto done;
    say(&sql, "select convert(varchar(30), getdate(), 126)");
    if (!(since = one(s, &sql, r))) goto done;
    // A database that was renamed keeps its files, so the name may be free while the files are not.
    for (int again = 1; again < 10; again++) {
        say(&sql, "restore database ");
        named(&sql, to);
        say(&sql, " from ");
        device(&sql, path);
        say(&sql, " with file = ");
        say(&sql, place);
        say(&sql, ", stats = 1");
        unsigned rows = 0, log = 0, other = 0;
        for (uint64_t i = 0; i < files->rows; i++) {
            char *name = cell(files, i, FILE_NAME), *kind = cell(files, i, FILE_KIND), more[16] = "", end[40] = "";
            if (again > 1) snprintf(more, sizeof more, "_%d", again);
            if (*kind == 'L') { if (log++) snprintf(end, sizeof end, "_log%u.ldf", log); else snprintf(end, sizeof end, "_log.ldf"); }
            else if (*kind == 'D') { if (rows++) snprintf(end, sizeof end, "_%u.ndf", rows); else snprintf(end, sizeof end, ".mdf"); }
            else snprintf(end, sizeof end, "_files%u", ++other);
            Buf goal = { 0 };
            say(&goal, *kind == 'L' ? logs : data);
            if (goal.len && !strchr("/\\", goal.data[goal.len - 1])) say(&goal, memchr(goal.data, '\\', goal.len) ? "\\" : "/");
            say(&goal, plain.data);
            say(&goal, more);
            say(&goal, end);
            buf_add(&goal, "", 1);
            say(&sql, ", move ");
            quoted(&sql, name);
            say(&sql, " to ");
            quoted(&sql, goal.data);
            free(goal.data);
            free(name);
            free(kind);
        }
        s->seen_rows = 0;
        Result *is = result_new();
        bool ok = go(s, &sql, is);
        bool busy = !ok && is->error && (strstr(is->error, plain.data) != NULL) && is->code && (!strcmp(is->code, "1834") || !strcmp(is->code, "3156") || !strcmp(is->code, "5170") || !strcmp(is->code, "3634") || !strcmp(is->code, "3142"));
        if (!ok && !busy) result_fail(r, is->status, is->error);
        result_drop(is);
        if (ok) break;
        if (busy && again < 9) continue;
        if (busy) result_fail(r, BQL_ERROR, "The files of this database are there already. Give it another name.");
        sweep(s, to, since, r);
        break;
    }
    if (r->status == BQL_OK) { result_columns(r, 0); r->affected = 0; r->written = 0; }
done:
    free(free_name);
    free(place);
    free(data);
    free(logs);
    free(since);
    free(sql.data);
    free(plain.data);
    result_drop(sets);
    result_drop(files);
}

void bak_run(Session *s, Request *q, Result *r) {
    const Statement *st = &q->list[0];
    s->seen_rows = s->seen_bytes = 0;
    if (!strcmp(st->sql, "save")) save(s, st, r);
    else if (!strcmp(st->sql, "look")) look(s, value(st, 0), r);
    else if (!strcmp(st->sql, "restore")) restore(s, st, r);
    else if (!strcmp(st->sql, "list")) list(s, r);
    else result_fail(r, BQL_ERROR, "There is nothing like this to do with a backup.");
}

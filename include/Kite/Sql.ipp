// SPDX-License-Identifier: Apache-2.0
#pragma once

#include "Library.h"
#include "Sql.h"

#ifdef KITE_STATIC_SQL_DRIVERS
#    ifdef KITE_ENABLE_SQLITE
#        include <sqlite3.h>
#    endif
#    ifdef KITE_ENABLE_MYSQL
#        include <mysql.h>
#    endif
#    ifdef KITE_ENABLE_POSTGRES
#        include <libpq-fe.h>
#    endif
#endif

namespace Kite
{
    namespace SqlDetail
    {
#ifdef KITE_ENABLE_SQLITE
#    ifndef KITE_STATIC_SQL_DRIVERS
        struct sqlite3;
        struct sqlite3_stmt;
        using sqlite3_int64 = int64;
        using sqlite3_destructor_type = void (*)(void*);

        inline constexpr int SQLITE_OK = 0;
        inline constexpr int SQLITE_BUSY = 5;
        inline constexpr int SQLITE_LOCKED = 6;
        inline constexpr int SQLITE_ROW = 100;
        inline constexpr int SQLITE_DONE = 101;
        inline constexpr int SQLITE_INTEGER = 1;
        inline constexpr int SQLITE_FLOAT = 2;
        inline constexpr int SQLITE_TEXT = 3;
        inline constexpr int SQLITE_BLOB = 4;
        inline constexpr int SQLITE_NULL = 5;
        inline constexpr int SQLITE_OPEN_READWRITE = 0x00000002;
        inline constexpr int SQLITE_OPEN_CREATE = 0x00000004;
        inline constexpr int SQLITE_OPEN_URI = 0x00000040;
        inline constexpr int SQLITE_OPEN_FULLMUTEX = 0x00010000;

        inline sqlite3_destructor_type sqliteTransientDestructor() noexcept
        {
            return reinterpret_cast<sqlite3_destructor_type>(~static_cast<decltype(sizeof(0))>(0));
        }
#        define SQLITE_TRANSIENT (::Kite::SqlDetail::sqliteTransientDestructor())
#    endif

        struct SqliteApi
        {
            bool loaded = false;
            String loadError;
            Library* lib = nullptr;

            int (*open_v2)(const char*, sqlite3**, int, const char*) = nullptr;
            int (*close_v2)(sqlite3*) = nullptr;
            const char* (*errmsg)(sqlite3*) = nullptr;
            int (*busy_timeout)(sqlite3*, int) = nullptr;
            int (*exec)(sqlite3*, const char*, int (*)(void*, int, char**, char**), void*, char**) = nullptr;
            int (*prepare_v2)(sqlite3*, const char*, int, sqlite3_stmt**, const char**) = nullptr;
            int (*finalize)(sqlite3_stmt*) = nullptr;
            int (*bind_null)(sqlite3_stmt*, int) = nullptr;
            int (*bind_int)(sqlite3_stmt*, int, int) = nullptr;
            int (*bind_int64)(sqlite3_stmt*, int, sqlite3_int64) = nullptr;
            int (*bind_double)(sqlite3_stmt*, int, double) = nullptr;
            int (*bind_blob)(sqlite3_stmt*, int, const void*, int, sqlite3_destructor_type) = nullptr;
            int (*bind_text)(sqlite3_stmt*, int, const char*, int, sqlite3_destructor_type) = nullptr;
            int (*column_count)(sqlite3_stmt*) = nullptr;
            const char* (*column_name)(sqlite3_stmt*, int) = nullptr;
            int (*step)(sqlite3_stmt*) = nullptr;
            int (*column_type)(sqlite3_stmt*, int) = nullptr;
            sqlite3_int64 (*column_int64)(sqlite3_stmt*, int) = nullptr;
            double (*column_double)(sqlite3_stmt*, int) = nullptr;
            const void* (*column_blob)(sqlite3_stmt*, int) = nullptr;
            const unsigned char* (*column_text)(sqlite3_stmt*, int) = nullptr;
            int (*column_bytes)(sqlite3_stmt*, int) = nullptr;
            int (*changes)(sqlite3*) = nullptr;
            sqlite3_int64 (*last_insert_rowid)(sqlite3*) = nullptr;
        };

        inline const SqliteApi& sqliteApi()
        {
            static SqliteApi api;
            static std::once_flag once;
            static Mutex initMutex;
            std::call_once(
                once,
                [&]()
                {
                    MutexLocker lock(initMutex);
#    ifdef KITE_STATIC_SQL_DRIVERS
                    api.open_v2 = &::sqlite3_open_v2;
                    api.close_v2 = &::sqlite3_close_v2;
                    api.errmsg = &::sqlite3_errmsg;
                    api.busy_timeout = &::sqlite3_busy_timeout;
                    api.exec = &::sqlite3_exec;
                    api.prepare_v2 = &::sqlite3_prepare_v2;
                    api.finalize = &::sqlite3_finalize;
                    api.bind_null = &::sqlite3_bind_null;
                    api.bind_int = &::sqlite3_bind_int;
                    api.bind_int64 = &::sqlite3_bind_int64;
                    api.bind_double = &::sqlite3_bind_double;
                    api.bind_blob = &::sqlite3_bind_blob;
                    api.bind_text = &::sqlite3_bind_text;
                    api.column_count = &::sqlite3_column_count;
                    api.column_name = &::sqlite3_column_name;
                    api.step = &::sqlite3_step;
                    api.column_type = &::sqlite3_column_type;
                    api.column_int64 = &::sqlite3_column_int64;
                    api.column_double = &::sqlite3_column_double;
                    api.column_blob = &::sqlite3_column_blob;
                    api.column_text = &::sqlite3_column_text;
                    api.column_bytes = &::sqlite3_column_bytes;
                    api.changes = &::sqlite3_changes;
                    api.last_insert_rowid = &::sqlite3_last_insert_rowid;
                    api.loaded = true;
#    else
                    api.lib = new Library();
                    const char* candidates[] = {"libsqlite3.so.0", "libsqlite3.so", "sqlite3.dll", "libsqlite3.dylib", "sqlite3"};
                    String lastErr;
                    for (const char* name : candidates)
                    {
                        api.lib->setFileName(String(name));
                        if (!api.lib->load())
                        {
                            lastErr = api.lib->errorString();
                            continue;
                        }
                        api.open_v2 = api.lib->resolve<decltype(api.open_v2)>("sqlite3_open_v2");
                        api.close_v2 = api.lib->resolve<decltype(api.close_v2)>("sqlite3_close_v2");
                        api.errmsg = api.lib->resolve<decltype(api.errmsg)>("sqlite3_errmsg");
                        api.busy_timeout = api.lib->resolve<decltype(api.busy_timeout)>("sqlite3_busy_timeout");
                        api.exec = api.lib->resolve<decltype(api.exec)>("sqlite3_exec");
                        api.prepare_v2 = api.lib->resolve<decltype(api.prepare_v2)>("sqlite3_prepare_v2");
                        api.finalize = api.lib->resolve<decltype(api.finalize)>("sqlite3_finalize");
                        api.bind_null = api.lib->resolve<decltype(api.bind_null)>("sqlite3_bind_null");
                        api.bind_int = api.lib->resolve<decltype(api.bind_int)>("sqlite3_bind_int");
                        api.bind_int64 = api.lib->resolve<decltype(api.bind_int64)>("sqlite3_bind_int64");
                        api.bind_double = api.lib->resolve<decltype(api.bind_double)>("sqlite3_bind_double");
                        api.bind_blob = api.lib->resolve<decltype(api.bind_blob)>("sqlite3_bind_blob");
                        api.bind_text = api.lib->resolve<decltype(api.bind_text)>("sqlite3_bind_text");
                        api.column_count = api.lib->resolve<decltype(api.column_count)>("sqlite3_column_count");
                        api.column_name = api.lib->resolve<decltype(api.column_name)>("sqlite3_column_name");
                        api.step = api.lib->resolve<decltype(api.step)>("sqlite3_step");
                        api.column_type = api.lib->resolve<decltype(api.column_type)>("sqlite3_column_type");
                        api.column_int64 = api.lib->resolve<decltype(api.column_int64)>("sqlite3_column_int64");
                        api.column_double = api.lib->resolve<decltype(api.column_double)>("sqlite3_column_double");
                        api.column_blob = api.lib->resolve<decltype(api.column_blob)>("sqlite3_column_blob");
                        api.column_text = api.lib->resolve<decltype(api.column_text)>("sqlite3_column_text");
                        api.column_bytes = api.lib->resolve<decltype(api.column_bytes)>("sqlite3_column_bytes");
                        api.changes = api.lib->resolve<decltype(api.changes)>("sqlite3_changes");
                        api.last_insert_rowid = api.lib->resolve<decltype(api.last_insert_rowid)>("sqlite3_last_insert_rowid");

                        if (api.open_v2 && api.close_v2 && api.errmsg && api.busy_timeout && api.exec &&
                            api.prepare_v2 && api.finalize && api.bind_null && api.bind_int && api.bind_int64 &&
                            api.bind_double && api.bind_blob && api.bind_text && api.column_count &&
                            api.column_name && api.step && api.column_type && api.column_int64 &&
                            api.column_double && api.column_blob && api.column_text && api.column_bytes &&
                            api.changes && api.last_insert_rowid)
                        {
                            api.loaded = true;
                            api.loadError.clear();
                            return;
                        }
                        lastErr = api.lib->errorString();
                        api.lib->unload();
                    }
                    api.loadError = lastErr.isEmpty()
                                        ? String("SQLite3 runtime library could not be loaded")
                                        : ("SQLite3 runtime library could not be loaded: " + lastErr);
#    endif
                }
            );
            return api;
        }
        class SqliteDriverConnection final : public SqlDriverConnection
        {
        public:
            ~SqliteDriverConnection() override { close(); }

            bool open(const SqlConnectOptions& opts, SqlError& outError) override
            {
                close();
                const SqliteApi& api = sqliteApi();
                if (!api.loaded)
                {
                    outError.type = SqlError::ConnectionError;
                    outError.text = api.loadError;
                    return false;
                }
                const String target = opts.databaseName.isEmpty() ? String(":memory:") : opts.databaseName;
                const int flags = SQLITE_OPEN_READWRITE | SQLITE_OPEN_CREATE | SQLITE_OPEN_FULLMUTEX | SQLITE_OPEN_URI;
                const int rc = api.open_v2(target.c_str(), &m_db, flags, nullptr);
                if (rc != SQLITE_OK)
                {
                    outError.type = SqlError::ConnectionError;
                    outError.nativeErrorCode = rc;
                    outError.text = m_db ? String(api.errmsg(m_db)) : String("sqlite3_open_v2 failed");
                    close();
                    return false;
                }
                if (opts.busyTimeoutMs > 0)
                    api.busy_timeout(m_db, opts.busyTimeoutMs);
                api.exec(m_db, "PRAGMA foreign_keys = ON;", nullptr, nullptr, nullptr);
                return true;
            }

            void close() override
            {
                if (m_db)
                {
                    sqliteApi().close_v2(m_db);
                    m_db = nullptr;
                }
            }

            bool isOpen() const override { return m_db != nullptr; }

            bool ping() override
            {
                if (!m_db)
                    return false;
                return sqliteApi().exec(m_db, "SELECT 1;", nullptr, nullptr, nullptr) == SQLITE_OK;
            }

            SqlExecutionResult execute(StringView sql, const List<Variant>& params) override
            {
                SqlExecutionResult res;
                const SqliteApi& api = sqliteApi();
                if (!m_db || !api.loaded)
                {
                    res.error.type = SqlError::ConnectionError;
                    res.error.text = "SQLite database is not open";
                    res.error.connectionLost = true;
                    return res;
                }

                sqlite3_stmt* stmt = nullptr;
                const int prepRc = api.prepare_v2(m_db, sql.data(), static_cast<int>(sql.size()), &stmt, nullptr);
                if (prepRc != SQLITE_OK || !stmt)
                {
                    res.error.type = SqlError::StatementError;
                    res.error.nativeErrorCode = prepRc;
                    res.error.text = api.errmsg(m_db);
                    return res;
                }

                struct StmtGuard
                {
                    const SqliteApi* fn;
                    sqlite3_stmt* s;
                    ~StmtGuard()
                    {
                        if (s && fn)
                            fn->finalize(s);
                    }
                } guard{&api, stmt};

                for (int i = 0; i < params.count(); ++i)
                {
                    const int bindIdx = i + 1;
                    const Variant& v = params[i];
                    int bindRc = SQLITE_OK;
                    if (!v.isValid() || v.isNull())
                    {
                        bindRc = api.bind_null(stmt, bindIdx);
                    }
                    else if (v.isBool())
                    {
                        bindRc = api.bind_int(stmt, bindIdx, v.toBool() ? 1 : 0);
                    }
                    else if (v.isInt() || v.isUInt())
                    {
                        bindRc = api.bind_int64(stmt, bindIdx, static_cast<sqlite3_int64>(v.toLongLong()));
                    }
                    else if (v.isDouble())
                    {
                        bindRc = api.bind_double(stmt, bindIdx, v.toDouble());
                    }
                    else if (v.isByteArray())
                    {
                        const ByteArray ba = v.toByteArray();
                        bindRc = api.bind_blob(
                            stmt, bindIdx, ba.constData(), static_cast<int>(ba.size()), SQLITE_TRANSIENT
                        );
                    }
                    else
                    {
                        const String s = v.toString();
                        bindRc = api.bind_text(
                            stmt, bindIdx, s.c_str(), static_cast<int>(s.size()), SQLITE_TRANSIENT
                        );
                    }

                    if (bindRc != SQLITE_OK)
                    {
                        res.error.type = SqlError::StatementError;
                        res.error.nativeErrorCode = bindRc;
                        res.error.text = api.errmsg(m_db);
                        return res;
                    }
                }

                const int colCount = api.column_count(stmt);
                std::shared_ptr<StringList> sharedCols;
                if (colCount > 0)
                {
                    sharedCols = std::make_shared<StringList>();
                    for (int c = 0; c < colCount; ++c)
                    {
                        const char* rawName = api.column_name(stmt, c);
                        sharedCols->append(rawName ? String(rawName) : String::number(c));
                    }
                }

                while (true)
                {
                    const int stepRc = api.step(stmt);
                    if (stepRc == SQLITE_ROW)
                    {
                        SqlRecord rec(sharedCols);
                        for (int c = 0; c < colCount; ++c)
                        {
                            const int colType = api.column_type(stmt, c);
                            if (colType == SQLITE_NULL)
                            {
                                rec.appendValue(Variant());
                            }
                            else if (colType == SQLITE_INTEGER)
                            {
                                rec.appendValue(Variant(static_cast<int64>(api.column_int64(stmt, c))));
                            }
                            else if (colType == SQLITE_FLOAT)
                            {
                                rec.appendValue(Variant(api.column_double(stmt, c)));
                            }
                            else if (colType == SQLITE_BLOB)
                            {
                                const void* blobPtr = api.column_blob(stmt, c);
                                const int blobLen = api.column_bytes(stmt, c);
                                ByteArray ba;
                                if (blobPtr && blobLen > 0)
                                    ba = ByteArray(static_cast<const char*>(blobPtr), blobLen);
                                rec.appendValue(Variant(std::move(ba)));
                            }
                            else
                            {
                                const unsigned char* txt = api.column_text(stmt, c);
                                const int txtLen = api.column_bytes(stmt, c);
                                String s;
                                if (txt && txtLen > 0)
                                    s = String(reinterpret_cast<const char*>(txt), txtLen);
                                rec.appendValue(Variant(std::move(s)));
                            }
                        }
                        res.rows.append(std::move(rec));
                    }
                    else if (stepRc == SQLITE_DONE)
                    {
                        res.ok = true;
                        res.rowsAffected = api.changes(m_db);
                        const sqlite3_int64 lastId = api.last_insert_rowid(m_db);
                        if (lastId > 0)
                            res.lastInsertId = Variant(static_cast<int64>(lastId));
                        break;
                    }
                    else
                    {
                        res.error.type = SqlError::StatementError;
                        res.error.nativeErrorCode = stepRc;
                        res.error.text = api.errmsg(m_db);
                        res.error.connectionLost = (stepRc == SQLITE_BUSY || stepRc == SQLITE_LOCKED);
                        break;
                    }
                }

                return res;
            }

            bool beginTransaction(SqlError& outError) override
            {
                auto r = execute("BEGIN IMMEDIATE TRANSACTION;", {});
                outError = r.error;
                return r.ok;
            }

            bool commitTransaction(SqlError& outError) override
            {
                auto r = execute("COMMIT;", {});
                outError = r.error;
                return r.ok;
            }

            bool rollbackTransaction(SqlError& outError) override
            {
                auto r = execute("ROLLBACK;", {});
                outError = r.error;
                return r.ok;
            }

        private:
            sqlite3* m_db = nullptr;
        };

        KITE_INLINE std::unique_ptr<SqlDriverConnection> createSqliteDriverConnection()
        {
            return std::make_unique<SqliteDriverConnection>();
        }
#    ifndef KITE_STATIC_SQL_DRIVERS
#        undef SQLITE_TRANSIENT
#    endif
#endif
#ifdef KITE_ENABLE_MYSQL
#    ifndef KITE_STATIC_SQL_DRIVERS
        struct MYSQL;
        struct MYSQL_RES;
        struct MYSQL_FIELD
        {
            char* name;
        };
        using MYSQL_ROW = char**;
        using my_ulonglong = unsigned long long;

        enum mysql_option
        {
            MYSQL_OPT_CONNECT_TIMEOUT = 0,
            MYSQL_SET_CHARSET_NAME = 7
        };
#    endif

        struct MysqlApi
        {
            bool loaded = false;
            String loadError;
            Library* lib = nullptr;

            MYSQL* (*init)(MYSQL*) = nullptr;
            int (*options)(MYSQL*, mysql_option, const void*) = nullptr;
            MYSQL* (*real_connect)(MYSQL*, const char*, const char*, const char*, const char*, unsigned int, const char*, unsigned long) = nullptr;
            unsigned int (*errno_fn)(MYSQL*) = nullptr;
            const char* (*error)(MYSQL*) = nullptr;
            void (*close)(MYSQL*) = nullptr;
            int (*ping)(MYSQL*) = nullptr;
            int (*real_query)(MYSQL*, const char*, unsigned long) = nullptr;
            my_ulonglong (*affected_rows)(MYSQL*) = nullptr;
            my_ulonglong (*insert_id)(MYSQL*) = nullptr;
            MYSQL_RES* (*store_result)(MYSQL*) = nullptr;
            unsigned int (*num_fields)(MYSQL_RES*) = nullptr;
            MYSQL_FIELD* (*fetch_field_direct)(MYSQL_RES*, unsigned int) = nullptr;
            MYSQL_ROW (*fetch_row)(MYSQL_RES*) = nullptr;
            unsigned long* (*fetch_lengths)(MYSQL_RES*) = nullptr;
            void (*free_result)(MYSQL_RES*) = nullptr;
            unsigned long (*real_escape_string)(MYSQL*, char*, const char*, unsigned long) = nullptr;
        };

        inline const MysqlApi& mysqlApi()
        {
            static MysqlApi api;
            static std::once_flag once;
            static Mutex initMutex;
            std::call_once(
                once,
                [&]()
                {
                    MutexLocker lock(initMutex);
#    ifdef KITE_STATIC_SQL_DRIVERS
                    api.init = &::mysql_init;
                    api.options = &::mysql_options;
                    api.real_connect = &::mysql_real_connect;
                    api.errno_fn = &::mysql_errno;
                    api.error = &::mysql_error;
                    api.close = &::mysql_close;
                    api.ping = &::mysql_ping;
                    api.real_query = &::mysql_real_query;
                    api.affected_rows = &::mysql_affected_rows;
                    api.insert_id = &::mysql_insert_id;
                    api.store_result = &::mysql_store_result;
                    api.num_fields = &::mysql_num_fields;
                    api.fetch_field_direct = &::mysql_fetch_field_direct;
                    api.fetch_row = &::mysql_fetch_row;
                    api.fetch_lengths = &::mysql_fetch_lengths;
                    api.free_result = &::mysql_free_result;
                    api.real_escape_string = &::mysql_real_escape_string;
                    api.loaded = true;
#    else
                    api.lib = new Library();
                    const char* candidates[] = {
                        "libmariadb.so.3",
                        "libmariadb.so",
                        "libmariadb.dll",
                        "libmariadb.dylib",
                        "libmysqlclient.so.21",
                        "libmysqlclient.so",
                        "libmysql.dll",
                        "libmysqlclient.dylib"
                    };
                    String lastErr;
                    for (const char* name : candidates)
                    {
                        api.lib->setFileName(String(name));
                        if (!api.lib->load())
                        {
                            lastErr = api.lib->errorString();
                            continue;
                        }
                        api.init = api.lib->resolve<decltype(api.init)>("mysql_init");
                        api.options = api.lib->resolve<decltype(api.options)>("mysql_options");
                        api.real_connect = api.lib->resolve<decltype(api.real_connect)>("mysql_real_connect");
                        api.errno_fn = api.lib->resolve<decltype(api.errno_fn)>("mysql_errno");
                        api.error = api.lib->resolve<decltype(api.error)>("mysql_error");
                        api.close = api.lib->resolve<decltype(api.close)>("mysql_close");
                        api.ping = api.lib->resolve<decltype(api.ping)>("mysql_ping");
                        api.real_query = api.lib->resolve<decltype(api.real_query)>("mysql_real_query");
                        api.affected_rows = api.lib->resolve<decltype(api.affected_rows)>("mysql_affected_rows");
                        api.insert_id = api.lib->resolve<decltype(api.insert_id)>("mysql_insert_id");
                        api.store_result = api.lib->resolve<decltype(api.store_result)>("mysql_store_result");
                        api.num_fields = api.lib->resolve<decltype(api.num_fields)>("mysql_num_fields");
                        api.fetch_field_direct = api.lib->resolve<decltype(api.fetch_field_direct)>("mysql_fetch_field_direct");
                        api.fetch_row = api.lib->resolve<decltype(api.fetch_row)>("mysql_fetch_row");
                        api.fetch_lengths = api.lib->resolve<decltype(api.fetch_lengths)>("mysql_fetch_lengths");
                        api.free_result = api.lib->resolve<decltype(api.free_result)>("mysql_free_result");
                        api.real_escape_string = api.lib->resolve<decltype(api.real_escape_string)>("mysql_real_escape_string");

                        if (api.init && api.options && api.real_connect && api.errno_fn && api.error &&
                            api.close && api.ping && api.real_query && api.affected_rows && api.insert_id &&
                            api.store_result && api.num_fields && api.fetch_field_direct && api.fetch_row &&
                            api.fetch_lengths && api.free_result && api.real_escape_string)
                        {
                            api.loaded = true;
                            api.loadError.clear();
                            return;
                        }
                        lastErr = api.lib->errorString();
                        api.lib->unload();
                    }
                    api.loadError = lastErr.isEmpty()
                                        ? String("MariaDB/MySQL client runtime library could not be loaded")
                                        : ("MariaDB/MySQL client runtime library could not be loaded: " + lastErr);
#    endif
                }
            );
            return api;
        }
        class MysqlDriverConnection final : public SqlDriverConnection
        {
        public:
            ~MysqlDriverConnection() override { close(); }

            bool open(const SqlConnectOptions& opts, SqlError& outError) override
            {
                close();
                const MysqlApi& api = mysqlApi();
                if (!api.loaded)
                {
                    outError.type = SqlError::ConnectionError;
                    outError.text = api.loadError;
                    return false;
                }
                m_conn = api.init(nullptr);
                if (!m_conn)
                {
                    outError.type = SqlError::ConnectionError;
                    outError.text = "mysql_init failed";
                    return false;
                }
                const unsigned int port = opts.port > 0 ? static_cast<unsigned int>(opts.port) : 3306U;
                api.options(m_conn, MYSQL_SET_CHARSET_NAME, "utf8mb4");
                if (opts.connectTimeoutMs > 0)
                {
                    const unsigned int timeoutSec = static_cast<unsigned int>(std::max<int64>(1, opts.connectTimeoutMs / 1000));
                    api.options(m_conn, MYSQL_OPT_CONNECT_TIMEOUT, &timeoutSec);
                }
                if (!api.real_connect(
                        m_conn,
                        opts.hostName.c_str(),
                        opts.userName.c_str(),
                        opts.password.c_str(),
                        opts.databaseName.c_str(),
                        port,
                        nullptr,
                        0
                    ))
                {
                    outError.type = SqlError::ConnectionError;
                    outError.nativeErrorCode = static_cast<int>(api.errno_fn(m_conn));
                    outError.text = api.error(m_conn);
                    close();
                    return false;
                }
                return true;
            }

            void close() override
            {
                if (m_conn)
                {
                    mysqlApi().close(m_conn);
                    m_conn = nullptr;
                }
            }

            bool isOpen() const override { return m_conn != nullptr; }

            bool ping() override
            {
                if (!m_conn)
                    return false;
                return mysqlApi().ping(m_conn) == 0;
            }

            SqlExecutionResult execute(StringView sql, const List<Variant>& params) override
            {
                SqlExecutionResult res;
                const MysqlApi& api = mysqlApi();
                if (!m_conn || !api.loaded)
                {
                    res.error.type = SqlError::ConnectionError;
                    res.error.text = "MySQL connection is not open";
                    res.error.connectionLost = true;
                    return res;
                }

                String finalSql = sql.toString();
                if (!params.isEmpty())
                {
                    String built;
                    int pIdx = 0;
                    for (sizetype i = 0; i < finalSql.size(); ++i)
                    {
                        if (finalSql[i] == '?' && pIdx < params.count())
                            built.append(escapeVariant(params[pIdx++]));
                        else
                            built.append(finalSql[i]);
                    }
                    finalSql = std::move(built);
                }

                if (api.real_query(m_conn, finalSql.c_str(), static_cast<unsigned long>(finalSql.size())) != 0)
                {
                    const unsigned int err = api.errno_fn(m_conn);
                    res.error.type = SqlError::StatementError;
                    res.error.nativeErrorCode = static_cast<int>(err);
                    res.error.text = api.error(m_conn);
                    res.error.connectionLost = (err == 2006 || err == 2013 || err == 4031);
                    return res;
                }

                res.ok = true;
                res.rowsAffected = static_cast<int64>(api.affected_rows(m_conn));
                const my_ulonglong insertId = api.insert_id(m_conn);
                if (insertId > 0)
                    res.lastInsertId = Variant(static_cast<int64>(insertId));

                MYSQL_RES* result = api.store_result(m_conn);
                if (result)
                {
                    const unsigned int numFields = api.num_fields(result);
                    auto sharedCols = std::make_shared<StringList>();
                    for (unsigned int i = 0; i < numFields; ++i)
                    {
                        MYSQL_FIELD* field = api.fetch_field_direct(result, i);
                        sharedCols->append(field && field->name ? String(field->name) : String::number(i));
                    }

                    MYSQL_ROW row;
                    while ((row = api.fetch_row(result)) != nullptr)
                    {
                        unsigned long* lengths = api.fetch_lengths(result);
                        SqlRecord rec(sharedCols);
                        for (unsigned int i = 0; i < numFields; ++i)
                        {
                            if (!row[i])
                                rec.appendValue(Variant());
                            else
                                rec.appendValue(Variant(String(row[i], static_cast<sizetype>(lengths[i]))));
                        }
                        res.rows.append(std::move(rec));
                    }
                    api.free_result(result);
                }
                return res;
            }

            bool beginTransaction(SqlError& outError) override
            {
                auto r = execute("START TRANSACTION;", {});
                outError = r.error;
                return r.ok;
            }

            bool commitTransaction(SqlError& outError) override
            {
                auto r = execute("COMMIT;", {});
                outError = r.error;
                return r.ok;
            }

            bool rollbackTransaction(SqlError& outError) override
            {
                auto r = execute("ROLLBACK;", {});
                outError = r.error;
                return r.ok;
            }

        private:
            String escapeVariant(const Variant& v)
            {
                if (!v.isValid() || v.isNull())
                    return "NULL";
                if (v.isBool())
                    return v.toBool() ? "1" : "0";
                if (v.isInt() || v.isUInt())
                    return String::number(v.toLongLong());
                if (v.isDouble())
                    return String::number(v.toDouble());
                const String raw = v.toString();
                ByteArray buf(raw.size() * 2 + 1, '\0');
                const unsigned long len = mysqlApi().real_escape_string(
                    m_conn, reinterpret_cast<char*>(buf.data()), raw.c_str(), static_cast<unsigned long>(raw.size())
                );
                String quoted("'");
                quoted.append(StringView(reinterpret_cast<const char*>(buf.data()), len));
                quoted.append('\'');
                return quoted;
            }

            MYSQL* m_conn = nullptr;
        };

        KITE_INLINE std::unique_ptr<SqlDriverConnection> createMysqlDriverConnection()
        {
            return std::make_unique<MysqlDriverConnection>();
        }
#endif
        KITE_INLINE String convertQuestionMarksToPgParams(StringView sql)
        {
            String out;
            out.reserve(sql.size() + 16);
            int paramIdx = 1;
            bool inSingleQuote = false;
            bool inDoubleQuote = false;
            for (sizetype i = 0; i < sql.size(); ++i)
            {
                const char ch = sql[i];
                if (ch == '\'' && !inDoubleQuote)
                {
                    if (inSingleQuote && i + 1 < sql.size() && sql[i + 1] == '\'')
                    {
                        out.append("''");
                        ++i;
                        continue;
                    }
                    inSingleQuote = !inSingleQuote;
                    out.append(ch);
                }
                else if (ch == '"' && !inSingleQuote)
                {
                    inDoubleQuote = !inDoubleQuote;
                    out.append(ch);
                }
                else if (ch == '?' && !inSingleQuote && !inDoubleQuote)
                {
                    out.append('$');
                    out.append(String::number(paramIdx++));
                }
                else
                {
                    out.append(ch);
                }
            }
            return out;
        }

#ifdef KITE_ENABLE_POSTGRES
#    ifndef KITE_STATIC_SQL_DRIVERS
        struct PGconn;
        struct PGresult;
        using Oid = unsigned int;

        enum ConnStatusType
        {
            CONNECTION_OK = 0,
            CONNECTION_BAD = 1
        };

        enum ExecStatusType
        {
            PGRES_EMPTY_QUERY = 0,
            PGRES_COMMAND_OK = 1,
            PGRES_TUPLES_OK = 2
        };

        inline constexpr int PG_DIAG_SQLSTATE = 'C';
#    endif

        struct PostgresApi
        {
            bool loaded = false;
            String loadError;
            Library* lib = nullptr;

            PGconn* (*connectdbParams)(const char* const*, const char* const*, int) = nullptr;
            ConnStatusType (*status)(const PGconn*) = nullptr;
            char* (*errorMessage)(const PGconn*) = nullptr;
            void (*finish)(PGconn*) = nullptr;
            PGresult* (*exec)(PGconn*, const char*) = nullptr;
            PGresult* (*execParams)(PGconn*, const char*, int, const Oid*, const char* const*, const int*, const int*, int) = nullptr;
            ExecStatusType (*resultStatus)(const PGresult*) = nullptr;
            char* (*resultErrorMessage)(const PGresult*) = nullptr;
            char* (*resultErrorField)(const PGresult*, int) = nullptr;
            void (*clear)(PGresult*) = nullptr;
            char* (*cmdTuples)(PGresult*) = nullptr;
            int (*nfields)(const PGresult*) = nullptr;
            int (*ntuples)(const PGresult*) = nullptr;
            char* (*fname)(const PGresult*, int) = nullptr;
            int (*getisnull)(const PGresult*, int, int) = nullptr;
            char* (*getvalue)(const PGresult*, int, int) = nullptr;
            int (*getlength)(const PGresult*, int, int) = nullptr;
            Oid (*ftype)(const PGresult*, int) = nullptr;
        };

        inline const PostgresApi& postgresApi()
        {
            static PostgresApi api;
            static std::once_flag once;
            static Mutex initMutex;
            std::call_once(
                once,
                [&]()
                {
                    MutexLocker lock(initMutex);
#    ifdef KITE_STATIC_SQL_DRIVERS
                    api.connectdbParams = &::PQconnectdbParams;
                    api.status = &::PQstatus;
                    api.errorMessage = &::PQerrorMessage;
                    api.finish = &::PQfinish;
                    api.exec = &::PQexec;
                    api.execParams = &::PQexecParams;
                    api.resultStatus = &::PQresultStatus;
                    api.resultErrorMessage = &::PQresultErrorMessage;
                    api.resultErrorField = &::PQresultErrorField;
                    api.clear = &::PQclear;
                    api.cmdTuples = &::PQcmdTuples;
                    api.nfields = &::PQnfields;
                    api.ntuples = &::PQntuples;
                    api.fname = &::PQfname;
                    api.getisnull = &::PQgetisnull;
                    api.getvalue = &::PQgetvalue;
                    api.getlength = &::PQgetlength;
                    api.ftype = &::PQftype;
                    api.loaded = true;
#    else
                    api.lib = new Library();
                    const char* candidates[] = {"libpq.so.5", "libpq.so", "libpq.dll", "libpq.dylib"};
                    String lastErr;
                    for (const char* name : candidates)
                    {
                        api.lib->setFileName(String(name));
                        if (!api.lib->load())
                        {
                            lastErr = api.lib->errorString();
                            continue;
                        }
                        api.connectdbParams = api.lib->resolve<decltype(api.connectdbParams)>("PQconnectdbParams");
                        api.status = api.lib->resolve<decltype(api.status)>("PQstatus");
                        api.errorMessage = api.lib->resolve<decltype(api.errorMessage)>("PQerrorMessage");
                        api.finish = api.lib->resolve<decltype(api.finish)>("PQfinish");
                        api.exec = api.lib->resolve<decltype(api.exec)>("PQexec");
                        api.execParams = api.lib->resolve<decltype(api.execParams)>("PQexecParams");
                        api.resultStatus = api.lib->resolve<decltype(api.resultStatus)>("PQresultStatus");
                        api.resultErrorMessage = api.lib->resolve<decltype(api.resultErrorMessage)>("PQresultErrorMessage");
                        api.resultErrorField = api.lib->resolve<decltype(api.resultErrorField)>("PQresultErrorField");
                        api.clear = api.lib->resolve<decltype(api.clear)>("PQclear");
                        api.cmdTuples = api.lib->resolve<decltype(api.cmdTuples)>("PQcmdTuples");
                        api.nfields = api.lib->resolve<decltype(api.nfields)>("PQnfields");
                        api.ntuples = api.lib->resolve<decltype(api.ntuples)>("PQntuples");
                        api.fname = api.lib->resolve<decltype(api.fname)>("PQfname");
                        api.getisnull = api.lib->resolve<decltype(api.getisnull)>("PQgetisnull");
                        api.getvalue = api.lib->resolve<decltype(api.getvalue)>("PQgetvalue");
                        api.getlength = api.lib->resolve<decltype(api.getlength)>("PQgetlength");
                        api.ftype = api.lib->resolve<decltype(api.ftype)>("PQftype");

                        if (api.connectdbParams && api.status && api.errorMessage && api.finish &&
                            api.exec && api.execParams && api.resultStatus && api.resultErrorMessage &&
                            api.resultErrorField && api.clear && api.cmdTuples && api.nfields &&
                            api.ntuples && api.fname && api.getisnull && api.getvalue &&
                            api.getlength && api.ftype)
                        {
                            api.loaded = true;
                            api.loadError.clear();
                            return;
                        }
                        lastErr = api.lib->errorString();
                        api.lib->unload();
                    }
                    api.loadError = lastErr.isEmpty()
                                        ? String("PostgreSQL (libpq) runtime library could not be loaded")
                                        : ("PostgreSQL (libpq) runtime library could not be loaded: " + lastErr);
#    endif
                }
            );
            return api;
        }
        class PostgresDriverConnection final : public SqlDriverConnection
        {
        public:
            ~PostgresDriverConnection() override { close(); }

            bool open(const SqlConnectOptions& opts, SqlError& outError) override
            {
                close();
                const PostgresApi& api = postgresApi();
                if (!api.loaded)
                {
                    outError.type = SqlError::ConnectionError;
                    outError.text = api.loadError;
                    return false;
                }
                const String portStr = String::number(opts.port > 0 ? opts.port : 5432);
                const String timeoutSec = opts.connectTimeoutMs > 0
                                              ? String::number(std::max<int64>(1, opts.connectTimeoutMs / 1000))
                                              : String("5");

                const char* keywords[8];
                const char* values[8];
                int n = 0;
                if (!opts.hostName.isEmpty()) { keywords[n] = "host"; values[n++] = opts.hostName.c_str(); }
                keywords[n] = "port"; values[n++] = portStr.c_str();
                if (!opts.databaseName.isEmpty()) { keywords[n] = "dbname"; values[n++] = opts.databaseName.c_str(); }
                if (!opts.userName.isEmpty()) { keywords[n] = "user"; values[n++] = opts.userName.c_str(); }
                if (!opts.password.isEmpty()) { keywords[n] = "password"; values[n++] = opts.password.c_str(); }
                keywords[n] = "connect_timeout"; values[n++] = timeoutSec.c_str();
                keywords[n] = "client_encoding"; values[n++] = "UTF8";
                keywords[n] = nullptr; values[n] = nullptr;

                m_conn = api.connectdbParams(keywords, values, 0);
                if (!m_conn || api.status(m_conn) != CONNECTION_OK)
                {
                    outError.type = SqlError::ConnectionError;
                    outError.text = m_conn ? String(api.errorMessage(m_conn)).trimmed() : String("PQconnectdbParams failed");
                    close();
                    return false;
                }
                return true;
            }

            void close() override
            {
                if (m_conn)
                {
                    postgresApi().finish(m_conn);
                    m_conn = nullptr;
                }
            }

            bool isOpen() const override
            {
                if (!m_conn)
                    return false;
                const PostgresApi& api = postgresApi();
                return api.loaded && api.status(m_conn) == CONNECTION_OK;
            }

            bool ping() override
            {
                const PostgresApi& api = postgresApi();
                if (!m_conn || !api.loaded || api.status(m_conn) != CONNECTION_OK)
                    return false;
                PGresult* r = api.exec(m_conn, "SELECT 1");
                if (!r)
                    return false;
                const bool ok = api.resultStatus(r) == PGRES_TUPLES_OK;
                api.clear(r);
                return ok;
            }

            SqlExecutionResult execute(StringView sql, const List<Variant>& params) override
            {
                SqlExecutionResult res;
                const PostgresApi& api = postgresApi();
                if (!m_conn || !api.loaded || api.status(m_conn) != CONNECTION_OK)
                {
                    res.error.type = SqlError::ConnectionError;
                    res.error.text = "PostgreSQL connection is not open";
                    res.error.connectionLost = true;
                    return res;
                }

                const String pgSql = convertQuestionMarksToPgParams(sql);
                const int nParams = params.count();

                List<String> strParams;
                List<ByteArray> blobParams;
                List<const char*> paramValues;
                List<int> paramLengths;
                List<int> paramFormats;

                for (int i = 0; i < nParams; ++i)
                {
                    const Variant& v = params[i];
                    if (!v.isValid() || v.isNull())
                    {
                        paramValues.append(nullptr);
                        paramLengths.append(0);
                        paramFormats.append(0);
                    }
                    else if (v.isBool())
                    {
                        strParams.append(v.toBool() ? String("true") : String("false"));
                        paramValues.append(strParams.back().c_str());
                        paramLengths.append(strParams.back().count());
                        paramFormats.append(0);
                    }
                    else if (v.isByteArray())
                    {
                        blobParams.append(v.toByteArray());
                        paramValues.append(blobParams.back().constCharData());
                        paramLengths.append(blobParams.back().count());
                        paramFormats.append(1);
                    }
                    else
                    {
                        strParams.append(v.toString());
                        paramValues.append(strParams.back().c_str());
                        paramLengths.append(strParams.back().count());
                        paramFormats.append(0);
                    }
                }

                PGresult* pgRes = api.execParams(
                    m_conn, pgSql.c_str(), nParams, nullptr,
                    nParams > 0 ? paramValues.data() : nullptr,
                    nParams > 0 ? paramLengths.data() : nullptr,
                    nParams > 0 ? paramFormats.data() : nullptr, 0
                );

                if (!pgRes)
                {
                    res.error.type = SqlError::StatementError;
                    res.error.text = String(api.errorMessage(m_conn)).trimmed();
                    res.error.connectionLost = (api.status(m_conn) != CONNECTION_OK);
                    return res;
                }

                const ExecStatusType st = api.resultStatus(pgRes);
                if (st != PGRES_COMMAND_OK && st != PGRES_TUPLES_OK)
                {
                    res.error.type = SqlError::StatementError;
                    res.error.text = String(api.resultErrorMessage(pgRes)).trimmed();
                    const char* sqlState = api.resultErrorField(pgRes, PG_DIAG_SQLSTATE);
                    if (sqlState && StringView(sqlState).startsWith("08"))
                        res.error.connectionLost = true;
                    if (api.status(m_conn) != CONNECTION_OK)
                        res.error.connectionLost = true;
                    api.clear(pgRes);
                    return res;
                }

                res.ok = true;
                const char* cmdTuples = api.cmdTuples(pgRes);
                if (cmdTuples && cmdTuples[0] != '\0')
                    res.rowsAffected = String(cmdTuples).toLongLong();

                if (st == PGRES_TUPLES_OK)
                {
                    const int numFields = api.nfields(pgRes);
                    const int numRows = api.ntuples(pgRes);
                    auto sharedCols = std::make_shared<StringList>();
                    for (int c = 0; c < numFields; ++c)
                    {
                        const char* fName = api.fname(pgRes, c);
                        sharedCols->append(fName ? String(fName) : String::number(c));
                    }

                    for (int r = 0; r < numRows; ++r)
                    {
                        SqlRecord rec(sharedCols);
                        for (int c = 0; c < numFields; ++c)
                        {
                            if (api.getisnull(pgRes, r, c))
                                rec.appendValue(Variant());
                            else
                            {
                                const char* val = api.getvalue(pgRes, r, c);
                                const int len = api.getlength(pgRes, r, c);
                                if (api.ftype(pgRes, c) == 16)
                                    rec.appendValue(Variant(len > 0 && (val[0] == 't' || val[0] == 'T' || val[0] == '1')));
                                else
                                    rec.appendValue(Variant(String(val, static_cast<sizetype>(len))));
                            }
                        }
                        res.rows.append(std::move(rec));
                    }

                    if (!res.rows.isEmpty() && res.rows.first().contains("id"))
                        res.lastInsertId = res.rows.first()["id"];
                }

                api.clear(pgRes);
                return res;
            }

            bool beginTransaction(SqlError& outError) override
            {
                auto r = execute("BEGIN;", {});
                outError = r.error;
                return r.ok;
            }

            bool commitTransaction(SqlError& outError) override
            {
                auto r = execute("COMMIT;", {});
                outError = r.error;
                return r.ok;
            }

            bool rollbackTransaction(SqlError& outError) override
            {
                auto r = execute("ROLLBACK;", {});
                outError = r.error;
                return r.ok;
            }

        private:
            PGconn* m_conn = nullptr;
        };

        KITE_INLINE std::unique_ptr<SqlDriverConnection> createPostgresDriverConnection()
        {
            return std::make_unique<PostgresDriverConnection>();
        }
#endif

        KITE_INLINE SqlRegistry& SqlRegistry::instance()
        {
            static SqlRegistry reg;
            return reg;
        }
    } // namespace SqlDetail
} // namespace Kite

#pragma once

#include <optional>
#include <string>
#include <utility>
#include <vector>

#include <sqlite3.h>

namespace industrialvision::database {

class DatabaseManager {
public:
    explicit DatabaseManager(std::string database_path = ":memory:")
        : database_path_(std::move(database_path)) {}

    DatabaseManager(const DatabaseManager&) = delete;
    DatabaseManager& operator=(const DatabaseManager&) = delete;

    ~DatabaseManager() {
        close();
    }

    bool open() {
        if (db_ != nullptr) {
            return true;
        }

        const int result = sqlite3_open_v2(
            database_path_.c_str(),
            &db_,
            SQLITE_OPEN_READWRITE | SQLITE_OPEN_CREATE | SQLITE_OPEN_FULLMUTEX,
            nullptr);
        if (result != SQLITE_OK) {
            last_error_ = db_ != nullptr ? sqlite3_errmsg(db_) : sqlite3_errstr(result);
            if (db_ != nullptr) {
                sqlite3_close_v2(db_);
                db_ = nullptr;
            }
            return false;
        }
        sqlite3_extended_result_codes(db_, 1);
        sqlite3_busy_timeout(db_, 5000);
        if (!execute("PRAGMA foreign_keys = ON") ||
            !execute("PRAGMA journal_mode = WAL") ||
            !execute("PRAGMA synchronous = NORMAL")) {
            close();
            return false;
        }
        return true;
    }

    void close() {
        if (db_ != nullptr) {
            sqlite3_close_v2(db_);
            db_ = nullptr;
        }
    }

    bool isOpen() const {
        return db_ != nullptr;
    }

    bool execute(const std::string& sql) {
        if (!open()) {
            return false;
        }

        char* error = nullptr;
        const int result = sqlite3_exec(db_, sql.c_str(), nullptr, nullptr, &error);
        if (result != SQLITE_OK) {
            last_error_ = error != nullptr ? error : sqlite3_errmsg(db_);
            sqlite3_free(error);
            return false;
        }
        return true;
    }

    int queryCount(const std::string& sql) const {
        if (!isOpen()) {
            return 0;
        }

        sqlite3_stmt* statement = nullptr;
        if (sqlite3_prepare_v2(db_, sql.c_str(), -1, &statement, nullptr) != SQLITE_OK) {
            last_error_ = sqlite3_errmsg(db_);
            return 0;
        }

        int count = 0;
        const int result = sqlite3_step(statement);
        if (result == SQLITE_ROW) {
            count = sqlite3_column_int(statement, 0);
        } else {
            last_error_ = sqlite3_errmsg(db_);
        }
        sqlite3_finalize(statement);
        return count;
    }

    bool initializeSchema() {
        if (!open() || !execute("BEGIN IMMEDIATE")) {
            return false;
        }

        static const std::vector<std::string> statements = {
            "CREATE TABLE IF NOT EXISTS users ("
            "id INTEGER PRIMARY KEY AUTOINCREMENT, "
            "username TEXT NOT NULL UNIQUE, "
            "display_name TEXT NOT NULL, "
            "role TEXT NOT NULL, "
            "password_hash TEXT NOT NULL);",
            "CREATE TABLE IF NOT EXISTS products ("
            "id INTEGER PRIMARY KEY AUTOINCREMENT, "
            "product_id TEXT NOT NULL UNIQUE, "
            "name TEXT NOT NULL, "
            "description TEXT DEFAULT '');",
            "CREATE TABLE IF NOT EXISTS recipes ("
            "id INTEGER PRIMARY KEY AUTOINCREMENT, "
            "recipe_id TEXT NOT NULL UNIQUE, "
            "product_id TEXT NOT NULL, "
            "recipe_name TEXT NOT NULL, "
            "version TEXT NOT NULL, "
            "definition_json TEXT NOT NULL, "
            "archived INTEGER NOT NULL DEFAULT 0);",
            "CREATE TABLE IF NOT EXISTS recipe_versions ("
            "id INTEGER PRIMARY KEY AUTOINCREMENT, "
            "recipe_id TEXT NOT NULL, "
            "product_id TEXT NOT NULL, "
            "version TEXT NOT NULL, "
            "created_at TEXT NOT NULL DEFAULT CURRENT_TIMESTAMP, "
            "definition_json TEXT NOT NULL);",
            "CREATE UNIQUE INDEX IF NOT EXISTS idx_recipe_versions_identity "
            "ON recipe_versions(recipe_id, version);",
            "CREATE INDEX IF NOT EXISTS idx_recipe_versions_history "
            "ON recipe_versions(recipe_id, id);",
            "CREATE TABLE IF NOT EXISTS inspection_results ("
            "id INTEGER PRIMARY KEY AUTOINCREMENT, "
            "inspection_id TEXT NOT NULL UNIQUE, "
            "recipe_id TEXT NOT NULL, "
            "product_id TEXT NOT NULL, "
            "product_name TEXT NOT NULL, "
            "passed INTEGER NOT NULL, "
            "score REAL NOT NULL DEFAULT 0.0, "
            "status TEXT NOT NULL, "
            "created_at TEXT NOT NULL DEFAULT CURRENT_TIMESTAMP, "
            "notes TEXT DEFAULT '', "
            "barcode TEXT NOT NULL DEFAULT '', "
            "recipe_version TEXT NOT NULL DEFAULT '', "
            "retest_of TEXT NOT NULL DEFAULT '', "
            "part_number TEXT NOT NULL DEFAULT '', "
            "serial_number TEXT NOT NULL DEFAULT '');"
        };

        for (const auto& statement : statements) {
            if (!execute(statement)) {
                sqlite3_exec(db_, "ROLLBACK", nullptr, nullptr, nullptr);
                return false;
            }
        }
        if (!ensureColumn("recipes", "archived", "INTEGER NOT NULL DEFAULT 0") ||
            !ensureColumn("users", "security_question", "TEXT NOT NULL DEFAULT ''") ||
            !ensureColumn("users", "security_answer", "TEXT NOT NULL DEFAULT ''") ||
            !ensureColumn("inspection_results", "barcode", "TEXT NOT NULL DEFAULT ''") ||
        !ensureColumn("inspection_results", "recipe_version", "TEXT NOT NULL DEFAULT ''") ||
        !ensureColumn("inspection_results", "retest_of", "TEXT NOT NULL DEFAULT ''") ||
        !ensureColumn("inspection_results", "part_number", "TEXT NOT NULL DEFAULT ''") ||
        !ensureColumn("inspection_results", "serial_number", "TEXT NOT NULL DEFAULT ''")) {
            sqlite3_exec(db_, "ROLLBACK", nullptr, nullptr, nullptr);
            return false;
        }
        if (!execute("COMMIT")) {
            sqlite3_exec(db_, "ROLLBACK", nullptr, nullptr, nullptr);
            return false;
        }
        return true;
    }

    sqlite3* handle() const {
        return db_;
    }

    bool backupTo(DatabaseManager& destination) {
        if (!open()) {
            destination.last_error_ = last_error_;
            return false;
        }
        if (!destination.open()) {
            return false;
        }
        sqlite3_backup* backup = sqlite3_backup_init(destination.db_, "main", db_, "main");
        if (backup == nullptr) {
            destination.last_error_ = sqlite3_errmsg(destination.db_);
            return false;
        }
        const int result = sqlite3_backup_step(backup, -1);
        const int finish = sqlite3_backup_finish(backup);
        if (result != SQLITE_DONE || finish != SQLITE_OK) {
            destination.last_error_ = sqlite3_errstr(result != SQLITE_DONE ? result : finish);
            return false;
        }
        return true;
    }

    const std::string& lastError() const {
        return last_error_;
    }

    void recordError(const std::string& error) {
        last_error_ = error;
    }

private:
    bool ensureColumn(const char* table, const char* column, const char* definition) {
        const std::string sql = std::string("PRAGMA table_info(") + table + ")";
        sqlite3_stmt* statement = nullptr;
        if (sqlite3_prepare_v2(db_, sql.c_str(), -1, &statement, nullptr) != SQLITE_OK) {
            last_error_ = sqlite3_errmsg(db_);
            return false;
        }
        bool found = false;
        int result = SQLITE_OK;
        while ((result = sqlite3_step(statement)) == SQLITE_ROW) {
            const auto* name = sqlite3_column_text(statement, 1);
            if (name != nullptr && std::string(reinterpret_cast<const char*>(name)) == column) {
                found = true;
                break;
            }
        }
        if (result != SQLITE_ROW && result != SQLITE_DONE) {
            last_error_ = sqlite3_errmsg(db_);
            sqlite3_finalize(statement);
            return false;
        }
        sqlite3_finalize(statement);
        if (found) {
            return true;
        }
        return execute(std::string("ALTER TABLE ") + table + " ADD COLUMN " + column + " " + definition);
    }

    std::string database_path_;
    sqlite3* db_ = nullptr;
    mutable std::string last_error_;
};

}  // namespace industrialvision::database

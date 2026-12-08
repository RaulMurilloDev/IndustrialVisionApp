#pragma once

#include <algorithm>
#include <optional>
#include <string>
#include <utility>
#include <vector>

#include "industrialvision/database/database_manager.hpp"

namespace industrialvision::database {

struct UserRecord {
    int id = 0;
    std::string username;
    std::string display_name;
    std::string role;
    std::string password_hash;
    std::string security_question;
    std::string security_answer;
};

struct ProductRecord {
    int id = 0;
    std::string product_id;
    std::string name;
    std::string description;
};

struct RecipeRecord {
    int id = 0;
    std::string recipe_id;
    std::string product_id;
    std::string recipe_name;
    std::string version;
    std::string definition_json;
    bool archived = false;
};

struct InspectionResultRecord {
    int id = 0;
    std::string inspection_id;
    std::string recipe_id;
    std::string product_id;
    std::string product_name;
    bool passed = false;
    double score = 0.0;
    std::string status;
    std::string created_at;
    std::string notes;
    std::string barcode;
    std::string recipe_version;
    std::string retest_of;
    std::string part_number;
    std::string serial_number;
};

class UserRepository {
public:
    explicit UserRepository(DatabaseManager& database)
        : database_(database) {}

    // The password is stored exactly as given (local plain-text accounts, by design); the column keeps
    // its historical name. Rows created earlier may still hold a "pbkdf2_sha256$..." value.
    bool createUser(const std::string& username,
                    const std::string& display_name,
                    const std::string& role,
                    const std::string& password_hash,
                    const std::string& security_question = {},
                    const std::string& security_answer = {}) {
        if (!database_.open()) {
            return false;
        }
        sqlite3_stmt* statement = nullptr;
        if (!prepare("INSERT INTO users (username, display_name, role, password_hash, "
                     "security_question, security_answer) VALUES (?, ?, ?, ?, ?, ?)",
                     &statement)) {
            return false;
        }
        const bool success = bindText(statement, 1, username) &&
                             bindText(statement, 2, display_name) &&
                             bindText(statement, 3, role) &&
                             bindText(statement, 4, password_hash) &&
                             bindText(statement, 5, security_question) &&
                             bindText(statement, 6, security_answer) &&
                             step(statement);
        sqlite3_finalize(statement);
        return success;
    }

    std::optional<UserRecord> findByUsername(const std::string& username) const {
        if (!database_.isOpen()) {
            return std::nullopt;
        }

        sqlite3_stmt* statement = nullptr;
        if (!prepare("SELECT id, username, display_name, role, password_hash, security_question, "
                     "security_answer FROM users WHERE username = ? COLLATE NOCASE",
                     &statement) ||
            !bindText(statement, 1, username)) {
            sqlite3_finalize(statement);
            return std::nullopt;
        }

        std::optional<UserRecord> record;
        const int result = sqlite3_step(statement);
        if (result == SQLITE_ROW) {
            record = UserRecord{
                sqlite3_column_int(statement, 0),
                columnText(statement, 1),
                columnText(statement, 2),
                columnText(statement, 3),
                columnText(statement, 4),
                columnText(statement, 5),
                columnText(statement, 6)
            };
        } else if (result != SQLITE_DONE) {
            database_.recordError(sqlite3_errmsg(database_.handle()));
        }
        sqlite3_finalize(statement);
        return record;
    }

    bool updatePassword(const std::string& username, const std::string& password) {
        if (!database_.isOpen()) {
            return false;
        }
        sqlite3_stmt* statement = nullptr;
        if (!prepare("UPDATE users SET password_hash = ? WHERE username = ?", &statement)) {
            return false;
        }
        const bool success = bindText(statement, 1, password) &&
                             bindText(statement, 2, username) &&
                             step(statement);
        if (success && sqlite3_changes(database_.handle()) == 0) {
            database_.recordError("User does not exist");
            sqlite3_finalize(statement);
            return false;
        }
        sqlite3_finalize(statement);
        return success;
    }

    bool updatePasswordAndSecurity(const std::string& username,
                                   const std::string& password,
                                   const std::string& security_question,
                                   const std::string& security_answer) {
        if (!database_.open()) {
            return false;
        }
        sqlite3_stmt* statement = nullptr;
        if (!prepare("UPDATE users SET password_hash = ?, security_question = ?, security_answer = ? "
                     "WHERE username = ? COLLATE NOCASE",
                     &statement)) {
            return false;
        }
        const bool success = bindText(statement, 1, password) &&
                             bindText(statement, 2, security_question) &&
                             bindText(statement, 3, security_answer) &&
                             bindText(statement, 4, username) &&
                             step(statement);
        if (success && sqlite3_changes(database_.handle()) == 0) {
            database_.recordError("User does not exist");
            sqlite3_finalize(statement);
            return false;
        }
        sqlite3_finalize(statement);
        return success;
    }

    bool listUsers(std::vector<UserRecord>& users) const {
        users.clear();
        if (!database_.isOpen()) {
            database_.recordError("Database is not open");
            return false;
        }
        sqlite3_stmt* statement = nullptr;
        if (!prepare("SELECT id, username, display_name, role FROM users ORDER BY username", &statement)) {
            return false;
        }
        int result = SQLITE_OK;
        while ((result = sqlite3_step(statement)) == SQLITE_ROW) {
            users.push_back({sqlite3_column_int(statement, 0),
                             columnText(statement, 1),
                             columnText(statement, 2),
                             columnText(statement, 3),
                             {}});
        }
        if (result != SQLITE_DONE) {
            database_.recordError(sqlite3_errmsg(database_.handle()));
            sqlite3_finalize(statement);
            users.clear();
            return false;
        }
        sqlite3_finalize(statement);
        return true;
    }

    bool updateRole(const std::string& username, const std::string& role) {
        if (!database_.isOpen()) {
            return false;
        }
        sqlite3_stmt* statement = nullptr;
        if (!prepare("UPDATE users SET role = ? WHERE username = ?", &statement)) {
            return false;
        }
        const bool success = bindText(statement, 1, role) &&
                             bindText(statement, 2, username) &&
                             step(statement);
        if (success && sqlite3_changes(database_.handle()) == 0) {
            database_.recordError("User does not exist");
            sqlite3_finalize(statement);
            return false;
        }
        sqlite3_finalize(statement);
        return success;
    }

    bool deleteUser(const std::string& username) {
        if (!database_.isOpen()) {
            return false;
        }
        sqlite3_stmt* statement = nullptr;
        if (!prepare("DELETE FROM users WHERE username = ?", &statement)) {
            return false;
        }
        const bool success = bindText(statement, 1, username) && step(statement);
        if (success && sqlite3_changes(database_.handle()) == 0) {
            database_.recordError("User does not exist");
            sqlite3_finalize(statement);
            return false;
        }
        sqlite3_finalize(statement);
        return success;
    }

private:
    bool prepare(const char* sql, sqlite3_stmt** statement) const {
        if (sqlite3_prepare_v2(database_.handle(), sql, -1, statement, nullptr) == SQLITE_OK) {
            return true;
        }
        database_.recordError(sqlite3_errmsg(database_.handle()));
        return false;
    }

    bool bindText(sqlite3_stmt* statement, int index, const std::string& value) const {
        if (sqlite3_bind_text64(statement, index, value.data(),
                                static_cast<sqlite3_uint64>(value.size()),
                                SQLITE_TRANSIENT, SQLITE_UTF8) == SQLITE_OK) {
            return true;
        }
        database_.recordError(sqlite3_errmsg(database_.handle()));
        return false;
    }

    bool step(sqlite3_stmt* statement) const {
        if (sqlite3_step(statement) == SQLITE_DONE) {
            return true;
        }
        database_.recordError(sqlite3_errmsg(database_.handle()));
        return false;
    }

    std::string columnText(sqlite3_stmt* statement, int column) const {
        const auto* value = sqlite3_column_text(statement, column);
        const int length = sqlite3_column_bytes(statement, column);
        return value != nullptr
                   ? std::string(reinterpret_cast<const char*>(value), static_cast<std::size_t>(length))
                   : std::string{};
    }

    DatabaseManager& database_;
};

class ProductRepository {
public:
    explicit ProductRepository(DatabaseManager& database)
        : database_(database) {}

    bool createProduct(const std::string& product_id,
                       const std::string& name,
                       const std::string& description = "") {
        if (!database_.open()) {
            return false;
        }

        const std::string sql =
            "INSERT INTO products (product_id, name, description) VALUES ('" +
            product_id + "', '" + name + "', '" + description + "');";
        return database_.execute(sql);
    }

    std::optional<ProductRecord> findByProductId(const std::string& product_id) const {
        if (!database_.isOpen()) {
            return std::nullopt;
        }

        const std::string sql = "SELECT id, product_id, name, description FROM products WHERE product_id = '" + product_id + "';";
        sqlite3_stmt* statement = nullptr;
        if (sqlite3_prepare_v2(database_.handle(), sql.c_str(), -1, &statement, nullptr) != SQLITE_OK) {
            return std::nullopt;
        }

        std::optional<ProductRecord> record;
        if (sqlite3_step(statement) == SQLITE_ROW) {
            record = ProductRecord{
                sqlite3_column_int(statement, 0),
                reinterpret_cast<const char*>(sqlite3_column_text(statement, 1)),
                reinterpret_cast<const char*>(sqlite3_column_text(statement, 2)),
                reinterpret_cast<const char*>(sqlite3_column_text(statement, 3))
            };
        }
        sqlite3_finalize(statement);
        return record;
    }

private:
    DatabaseManager& database_;
};

class RecipeRepository {
public:
    explicit RecipeRepository(DatabaseManager& database)
        : database_(database) {}

    bool createRecipe(const std::string& recipe_id,
                      const std::string& product_id,
                      const std::string& recipe_name,
                      const std::string& version,
                      const std::string& definition_json) {
        return createRecipeVersions({{0, recipe_id, product_id, recipe_name, version, definition_json}});
    }

    bool createRecipeVersions(const std::vector<RecipeRecord>& versions) {
        if (versions.empty() || !database_.open() || !database_.execute("BEGIN IMMEDIATE")) {
            return false;
        }
        for (const auto& version : versions) {
            if (!insertRecipeVersion(version)) {
                sqlite3_exec(database_.handle(), "ROLLBACK", nullptr, nullptr, nullptr);
                return false;
            }
        }
        if (!database_.execute("COMMIT")) {
            sqlite3_exec(database_.handle(), "ROLLBACK", nullptr, nullptr, nullptr);
            return false;
        }
        return true;
    }

private:
    bool insertRecipeVersion(const RecipeRecord& record) {
        sqlite3_stmt* statement = nullptr;
        const char* upsert_sql =
            "INSERT INTO recipes (recipe_id, product_id, recipe_name, version, definition_json) "
            "VALUES (?, ?, ?, ?, ?) "
            "ON CONFLICT(recipe_id) DO UPDATE SET "
            "product_id = excluded.product_id, recipe_name = excluded.recipe_name, "
            "version = excluded.version, definition_json = excluded.definition_json, archived = 0";
        bool success = prepare(upsert_sql, &statement) &&
                       bindText(statement, 1, record.recipe_id) &&
                       bindText(statement, 2, record.product_id) &&
                       bindText(statement, 3, record.recipe_name) &&
                       bindText(statement, 4, record.version) &&
                       bindText(statement, 5, record.definition_json) &&
                       step(statement);
        sqlite3_finalize(statement);
        statement = nullptr;

        const char* version_sql =
            "INSERT INTO recipe_versions (recipe_id, product_id, version, definition_json) "
            "VALUES (?, ?, ?, ?)";
        if (success) {
            success = prepare(version_sql, &statement) &&
                      bindText(statement, 1, record.recipe_id) &&
                      bindText(statement, 2, record.product_id) &&
                      bindText(statement, 3, record.version) &&
                      bindText(statement, 4, record.definition_json) &&
                      step(statement);
        }
        sqlite3_finalize(statement);

        return success;
    }

public:
    std::optional<RecipeRecord> findByRecipeId(const std::string& recipe_id) const {
        if (!database_.isOpen()) {
            return std::nullopt;
        }

        sqlite3_stmt* statement = nullptr;
        if (!prepare("SELECT id, recipe_id, product_id, recipe_name, version, definition_json "
                     "FROM recipes WHERE recipe_id = ?", &statement) ||
            !bindText(statement, 1, recipe_id)) {
            sqlite3_finalize(statement);
            return std::nullopt;
        }

        std::optional<RecipeRecord> record;
        const int result = sqlite3_step(statement);
        if (result == SQLITE_ROW) {
            record = RecipeRecord{
                sqlite3_column_int(statement, 0),
                columnText(statement, 1),
                columnText(statement, 2),
                columnText(statement, 3),
                columnText(statement, 4),
                columnText(statement, 5)
            };
        } else if (result != SQLITE_DONE) {
            database_.recordError(sqlite3_errmsg(database_.handle()));
        }
        sqlite3_finalize(statement);
        return record;
    }

    bool listVersions(std::vector<RecipeRecord>& records, bool include_archived = false) const {
        records.clear();
        if (!database_.isOpen()) {
            database_.recordError("Database is not open");
            return false;
        }

        sqlite3_stmt* statement = nullptr;
        const char* sql = include_archived
            ? "SELECT v.id, v.recipe_id, v.product_id, v.version, v.definition_json, r.archived "
              "FROM recipe_versions v JOIN recipes r ON r.recipe_id = v.recipe_id ORDER BY v.id"
            : "SELECT v.id, v.recipe_id, v.product_id, v.version, v.definition_json, r.archived "
              "FROM recipe_versions v JOIN recipes r ON r.recipe_id = v.recipe_id "
              "WHERE r.archived = 0 ORDER BY v.id";
        if (!prepare(sql, &statement)) {
            return false;
        }

        int result = SQLITE_OK;
        while ((result = sqlite3_step(statement)) == SQLITE_ROW) {
            RecipeRecord record;
            record.id = sqlite3_column_int(statement, 0);
            record.recipe_id = columnText(statement, 1);
            record.product_id = columnText(statement, 2);
            record.recipe_name = record.recipe_id;
            record.version = columnText(statement, 3);
            record.definition_json = columnText(statement, 4);
            record.archived = sqlite3_column_int(statement, 5) != 0;
            records.push_back(std::move(record));
        }
        if (result != SQLITE_DONE) {
            database_.recordError(sqlite3_errmsg(database_.handle()));
            sqlite3_finalize(statement);
            records.clear();
            return false;
        }
        sqlite3_finalize(statement);
        return true;
    }

    bool archiveRecipe(const std::string& recipe_id) {
        if (!database_.open() || !database_.execute("BEGIN IMMEDIATE")) {
            return false;
        }
        sqlite3_stmt* statement = nullptr;
        if (!prepare("UPDATE recipes SET archived = 1 WHERE recipe_id = ? AND archived = 0", &statement) ||
            !bindText(statement, 1, recipe_id) ||
            sqlite3_step(statement) != SQLITE_DONE) {
            if (statement != nullptr) {
                database_.recordError(sqlite3_errmsg(database_.handle()));
                sqlite3_finalize(statement);
            }
            sqlite3_exec(database_.handle(), "ROLLBACK", nullptr, nullptr, nullptr);
            return false;
        }
        const int changed = sqlite3_changes(database_.handle());
        sqlite3_finalize(statement);
        if (changed == 0) {
            database_.recordError("Active recipe does not exist");
            sqlite3_exec(database_.handle(), "ROLLBACK", nullptr, nullptr, nullptr);
            return false;
        }
        if (!database_.execute("COMMIT")) {
            sqlite3_exec(database_.handle(), "ROLLBACK", nullptr, nullptr, nullptr);
            return false;
        }
        return true;
    }

    // Permanently removes the recipe and every stored recipe version. Inspection history is
    // retained because it may be needed for auditability and is not the active recipe definition.
    bool deleteRecipe(const std::string& recipe_id) {
        if (!database_.open() || !database_.execute("BEGIN IMMEDIATE")) {
            return false;
        }
        sqlite3_stmt* statement = nullptr;
        if (!prepare("DELETE FROM recipe_versions WHERE recipe_id = ?", &statement) ||
            !bindText(statement, 1, recipe_id) ||
            sqlite3_step(statement) != SQLITE_DONE) {
            if (statement != nullptr) {
                database_.recordError(sqlite3_errmsg(database_.handle()));
                sqlite3_finalize(statement);
            }
            sqlite3_exec(database_.handle(), "ROLLBACK", nullptr, nullptr, nullptr);
            return false;
        }
        sqlite3_finalize(statement);
        statement = nullptr;
        if (!prepare("DELETE FROM recipes WHERE recipe_id = ?", &statement) ||
            !bindText(statement, 1, recipe_id) ||
            sqlite3_step(statement) != SQLITE_DONE) {
            if (statement != nullptr) {
                database_.recordError(sqlite3_errmsg(database_.handle()));
                sqlite3_finalize(statement);
            }
            sqlite3_exec(database_.handle(), "ROLLBACK", nullptr, nullptr, nullptr);
            return false;
        }
        const int changed = sqlite3_changes(database_.handle());
        sqlite3_finalize(statement);
        if (changed == 0) {
            database_.recordError("Recipe does not exist");
            sqlite3_exec(database_.handle(), "ROLLBACK", nullptr, nullptr, nullptr);
            return false;
        }
        if (!database_.execute("COMMIT")) {
            sqlite3_exec(database_.handle(), "ROLLBACK", nullptr, nullptr, nullptr);
            return false;
        }
        return true;
    }

    // Removes exactly one stored version. The parent recipe row is dropped only when its last
    // version is removed; otherwise it is re-pointed at the newest remaining version.
    bool deleteRecipeVersion(const std::string& recipe_id, const std::string& version) {
        if (!database_.open() || !database_.execute("BEGIN IMMEDIATE")) {
            return false;
        }
        const auto fail = [this](sqlite3_stmt* statement) {
            if (statement != nullptr) {
                database_.recordError(sqlite3_errmsg(database_.handle()));
                sqlite3_finalize(statement);
            }
            sqlite3_exec(database_.handle(), "ROLLBACK", nullptr, nullptr, nullptr);
            return false;
        };

        sqlite3_stmt* statement = nullptr;
        if (!prepare("DELETE FROM recipe_versions WHERE recipe_id = ? AND version = ?", &statement) ||
            !bindText(statement, 1, recipe_id) || !bindText(statement, 2, version) ||
            sqlite3_step(statement) != SQLITE_DONE) {
            return fail(statement);
        }
        const int removed = sqlite3_changes(database_.handle());
        sqlite3_finalize(statement);
        statement = nullptr;
        if (removed == 0) {
            database_.recordError("Recipe version does not exist");
            sqlite3_exec(database_.handle(), "ROLLBACK", nullptr, nullptr, nullptr);
            return false;
        }

        if (!prepare("SELECT product_id, version, definition_json FROM recipe_versions "
                     "WHERE recipe_id = ? ORDER BY id DESC LIMIT 1", &statement) ||
            !bindText(statement, 1, recipe_id)) {
            return fail(statement);
        }
        const int latest = sqlite3_step(statement);
        if (latest != SQLITE_ROW && latest != SQLITE_DONE) {
            return fail(statement);
        }
        std::string product_id;
        std::string latest_version;
        std::string definition;
        if (latest == SQLITE_ROW) {
            product_id = columnText(statement, 0);
            latest_version = columnText(statement, 1);
            definition = columnText(statement, 2);
        }
        sqlite3_finalize(statement);
        statement = nullptr;

        if (latest == SQLITE_DONE) {
            if (!prepare("DELETE FROM recipes WHERE recipe_id = ?", &statement) ||
                !bindText(statement, 1, recipe_id) ||
                sqlite3_step(statement) != SQLITE_DONE) {
                return fail(statement);
            }
        } else if (!prepare("UPDATE recipes SET product_id = ?, version = ?, definition_json = ? "
                            "WHERE recipe_id = ?", &statement) ||
                   !bindText(statement, 1, product_id) || !bindText(statement, 2, latest_version) ||
                   !bindText(statement, 3, definition) || !bindText(statement, 4, recipe_id) ||
                   sqlite3_step(statement) != SQLITE_DONE) {
            return fail(statement);
        }
        sqlite3_finalize(statement);

        if (!database_.execute("COMMIT")) {
            sqlite3_exec(database_.handle(), "ROLLBACK", nullptr, nullptr, nullptr);
            return false;
        }
        return true;
    }

private:
    bool prepare(const char* sql, sqlite3_stmt** statement) const {
        if (sqlite3_prepare_v2(database_.handle(), sql, -1, statement, nullptr) == SQLITE_OK) {
            return true;
        }
        database_.recordError(sqlite3_errmsg(database_.handle()));
        return false;
    }

    bool bindText(sqlite3_stmt* statement, int index, const std::string& value) const {
        if (sqlite3_bind_text64(statement, index, value.data(),
                                static_cast<sqlite3_uint64>(value.size()),
                                SQLITE_TRANSIENT, SQLITE_UTF8) == SQLITE_OK) {
            return true;
        }
        database_.recordError(sqlite3_errmsg(database_.handle()));
        return false;
    }

    bool step(sqlite3_stmt* statement) const {
        if (sqlite3_step(statement) == SQLITE_DONE) {
            return true;
        }
        database_.recordError(sqlite3_errmsg(database_.handle()));
        return false;
    }

    std::string columnText(sqlite3_stmt* statement, int column) const {
        const auto* value = sqlite3_column_text(statement, column);
        const int length = sqlite3_column_bytes(statement, column);
        return value != nullptr
                   ? std::string(reinterpret_cast<const char*>(value), static_cast<std::size_t>(length))
                   : std::string{};
    }

    DatabaseManager& database_;
};

class ResultRepository {
public:
    explicit ResultRepository(DatabaseManager& database)
        : database_(database) {}

    int count() const {
        if (!database_.isOpen()) {
            database_.recordError("Database is not open");
            return -1;
        }
        sqlite3_stmt* statement = nullptr;
        if (!prepare("SELECT COUNT(*) FROM inspection_results", &statement)) {
            return -1;
        }
        int count = -1;
        if (sqlite3_step(statement) == SQLITE_ROW) {
            count = sqlite3_column_int(statement, 0);
        } else {
            database_.recordError(sqlite3_errmsg(database_.handle()));
        }
        sqlite3_finalize(statement);
        return count;
    }

    int pruneOldest(int record_count) {
        if (record_count <= 0) {
            return 0;
        }
        if (!database_.open()) {
            return -1;
        }
        sqlite3_stmt* statement = nullptr;
        if (!prepare("DELETE FROM inspection_results "
                     "WHERE id IN (SELECT id FROM inspection_results "
                     "ORDER BY id ASC LIMIT ?)",
                     &statement) ||
            sqlite3_bind_int(statement, 1, record_count) != SQLITE_OK) {
            sqlite3_finalize(statement);
            return -1;
        }
        if (sqlite3_step(statement) != SQLITE_DONE) {
            database_.recordError(sqlite3_errmsg(database_.handle()));
            sqlite3_finalize(statement);
            return -1;
        }
        const int deleted = sqlite3_changes(database_.handle());
        sqlite3_finalize(statement);
        return deleted;
    }

    bool createResult(const std::string& inspection_id,
                      const std::string& recipe_id,
                      const std::string& product_id,
                      const std::string& product_name,
                      bool passed,
                      double score,
                      const std::string& status = "PASS",
                      const std::string& notes = "",
                      const std::string& barcode = "",
                      const std::string& recipe_version = "",
                      const std::string& retest_of = "",
                      const std::string& part_number = "",
                      const std::string& serial_number = "") {
        if (!database_.open()) {
            return false;
        }
        sqlite3_stmt* statement = nullptr;
        if (!prepare("INSERT INTO inspection_results "
                     "(inspection_id, recipe_id, product_id, product_name, passed, score, status, notes, barcode, recipe_version, retest_of, part_number, serial_number) "
                     "VALUES (?, ?, ?, ?, ?, ?, ?, ?, ?, ?, ?, ?, ?)", &statement)) {
            return false;
        }
        const bool bound =
            bindText(statement, 1, inspection_id) &&
            bindText(statement, 2, recipe_id) &&
            bindText(statement, 3, product_id) &&
            bindText(statement, 4, product_name) &&
            sqlite3_bind_int(statement, 5, passed ? 1 : 0) == SQLITE_OK &&
            sqlite3_bind_double(statement, 6, score) == SQLITE_OK &&
            bindText(statement, 7, status) &&
            bindText(statement, 8, notes) &&
            bindText(statement, 9, barcode) &&
            bindText(statement, 10, recipe_version) &&
            bindText(statement, 11, retest_of) &&
            bindText(statement, 12, part_number) &&
            bindText(statement, 13, serial_number);
        const bool success = bound && step(statement);
        sqlite3_finalize(statement);
        return success;
    }

    bool clearAll() {
        if (!database_.open()) {
            return false;
        }
        sqlite3_stmt* statement = nullptr;
        if (!prepare("DELETE FROM inspection_results", &statement)) {
            return false;
        }
        const bool success = step(statement);
        sqlite3_finalize(statement);
        return success;
    }

    std::optional<InspectionResultRecord> findByInspectionId(const std::string& inspection_id) const {
        if (!database_.isOpen()) {
            return std::nullopt;
        }

        sqlite3_stmt* statement = nullptr;
        if (!prepare("SELECT id, inspection_id, recipe_id, product_id, product_name, passed, score, "
                     "status, created_at, notes, barcode, recipe_version, retest_of, part_number, serial_number FROM inspection_results WHERE inspection_id = ?",
                     &statement) ||
            !bindText(statement, 1, inspection_id)) {
            sqlite3_finalize(statement);
            return std::nullopt;
        }

        std::optional<InspectionResultRecord> record;
        if (sqlite3_step(statement) == SQLITE_ROW) {
            record = readRecord(statement);
        }
        sqlite3_finalize(statement);
        return record;
    }

    bool listRecent(std::vector<InspectionResultRecord>& records, int limit = 500) const {
        records.clear();
        if (!database_.isOpen()) {
            database_.recordError("Database is not open");
            return false;
        }
        sqlite3_stmt* statement = nullptr;
        if (!prepare("SELECT id, inspection_id, recipe_id, product_id, product_name, passed, score, "
                     "status, created_at, notes, barcode, recipe_version, retest_of, part_number, serial_number FROM inspection_results ORDER BY id DESC LIMIT ?",
                     &statement) ||
            sqlite3_bind_int(statement, 1, std::clamp(limit, 1, 10000)) != SQLITE_OK) {
            sqlite3_finalize(statement);
            return false;
        }
        int result = SQLITE_OK;
        while ((result = sqlite3_step(statement)) == SQLITE_ROW) {
            records.push_back(readRecord(statement));
        }
        if (result != SQLITE_DONE) {
            database_.recordError(sqlite3_errmsg(database_.handle()));
            sqlite3_finalize(statement);
            records.clear();
            return false;
        }
        sqlite3_finalize(statement);
        return true;
    }

private:
    bool prepare(const char* sql, sqlite3_stmt** statement) const {
        if (sqlite3_prepare_v2(database_.handle(), sql, -1, statement, nullptr) == SQLITE_OK) {
            return true;
        }
        database_.recordError(sqlite3_errmsg(database_.handle()));
        return false;
    }

    bool bindText(sqlite3_stmt* statement, int index, const std::string& value) const {
        if (sqlite3_bind_text64(statement, index, value.data(),
                                static_cast<sqlite3_uint64>(value.size()),
                                SQLITE_TRANSIENT, SQLITE_UTF8) == SQLITE_OK) {
            return true;
        }
        database_.recordError(sqlite3_errmsg(database_.handle()));
        return false;
    }

    bool step(sqlite3_stmt* statement) const {
        if (sqlite3_step(statement) == SQLITE_DONE) {
            return true;
        }
        database_.recordError(sqlite3_errmsg(database_.handle()));
        return false;
    }

    static std::string columnText(sqlite3_stmt* statement, int column) {
        const auto* value = sqlite3_column_text(statement, column);
        const int length = sqlite3_column_bytes(statement, column);
        return value != nullptr
                   ? std::string(reinterpret_cast<const char*>(value), static_cast<std::size_t>(length))
                   : std::string{};
    }

    static InspectionResultRecord readRecord(sqlite3_stmt* statement) {
        return {
            sqlite3_column_int(statement, 0),
            columnText(statement, 1),
            columnText(statement, 2),
            columnText(statement, 3),
            columnText(statement, 4),
            sqlite3_column_int(statement, 5) != 0,
            sqlite3_column_double(statement, 6),
            columnText(statement, 7),
            columnText(statement, 8),
            columnText(statement, 9),
            columnText(statement, 10),
            columnText(statement, 11),
            columnText(statement, 12),
            columnText(statement, 13),
            columnText(statement, 14)
        };
    }

    DatabaseManager& database_;
};

}  // namespace industrialvision::database

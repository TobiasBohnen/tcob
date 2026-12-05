// Copyright (c) 2026 Tobias Bohnen
//
// This software is released under the MIT License.
// https://opensource.org/licenses/MIT

#include "tcob/data/SqliteStatement.hpp"

#include <format>
#include <utility>
#include <vector>

#include "tcob/core/Logger.hpp"
#include "tcob/core/StringUtils.hpp"
#include "tcob/data/Sqlite.hpp"

namespace tcob::db {

////////////////////////////////////////////////////////////

statement::statement(database_view db)
    : _db {db}
    , _stmt {nullptr}
{
}

statement::~statement()
{
    _stmt.finalize();
}

statement::statement(statement&& other) noexcept
    : _db {std::exchange(other._db, database_view {nullptr})}
    , _stmt {std::exchange(other._stmt, statement_view {nullptr})}
{
}

auto statement::operator=(statement&& other) noexcept -> statement&
{
    std::swap(_db, other._db);
    std::swap(_stmt, other._stmt);
    return *this;
}

auto statement::prepare(utf8_string const& sql) -> bool
{
    _stmt.finalize();
    _stmt = _db.prepare(sql);
    if (!is_valid()) {
        logger::Error("sqlite: {}", _db.error_message());
        return false;
    }
    return true;
}

auto statement::step() const -> step_status
{
    auto retValue {_stmt.step()};
    if (retValue == step_status::Error) {
        logger::Error("sqlite: {}", _db.error_message());
    }
    return retValue;
}

auto statement::get_column_name(i32 col) const -> utf8_string
{
    return _stmt.get_column_name(col);
}

auto statement::column_count() const -> i32
{
    return _stmt.column_count();
}

auto statement::get_db() const -> database_view
{
    return _db;
}

auto statement::is_valid() const -> bool
{
    return static_cast<bool>(_stmt);
}

////////////////////////////////////////////////////////////

update_statement::update_statement(database_view db, utf8_string const& schemaName, utf8_string const& table, utf8_string const& columns)
    : statement {db}
{
    // UPDATE table_name
    // SET column1 = value1, column2 = value2...., columnN = valueN
    // WHERE [condition];

    // create query
    _sql = std::format(R"(UPDATE "{}"."{}" SET {})", schemaName, table, columns);
}

auto update_statement::query_string() const -> utf8_string
{
    return std::format("{} WHERE {};", _sql, _where);
}

////////////////////////////////////////////////////////////

insert_statement::insert_statement(database_view db, mode mode, utf8_string const& schemaName, utf8_string const& table, utf8_string const& columns, usize columnCount)
    : statement {db}
    , _columnCount {columnCount}
{
    // INSERT (OR IGNORE) INTO TABLE_NAME [(column1, column2, column3,...columnN)]
    // VALUES (value1, value2, value3,...valueN);

    string modeStr;
    switch (mode) {
    case mode::Normal:  modeStr = " "; break;
    case mode::Ignore:  modeStr = " OR IGNORE "; break;
    case mode::Replace: modeStr = " OR REPLACE "; break;
    }

    // create query
    _sql = std::format(R"(INSERT{}INTO "{}"."{}" ({}))", modeStr, schemaName, table, columns);
}

auto insert_statement::query_string(usize columnCount, usize rowCount) const -> utf8_string
{
    // values
    auto const paramLine {"(" + helper::rep("?", columnCount, ", ") + ")"};
    auto const paramLines {helper::join(std::vector<utf8_string>(rowCount, paramLine), ", ")};
    return std::format("{} VALUES {};", _sql, paramLines);
}

////////////////////////////////////////////////////////////

auto upsert::str(std::vector<utf8_string> const& rawColumnStrings) const -> utf8_string
{
    utf8_string setClauses;
    auto const& updateCols {UpdateColumns.empty() ? rawColumnStrings : UpdateColumns};
    for (auto const& col : updateCols) {
        if (col == ConflictColumn) { continue; }
        if (!setClauses.empty()) { setClauses += ", "; }
        setClauses += std::format(R"("{}" = excluded."{}")", col, col);
    }
    return std::format(R"( ON CONFLICT("{}") DO UPDATE SET {})", ConflictColumn, setClauses);
}

upsert_statement::upsert_statement(database_view db, utf8_string conflict, utf8_string const& schemaName, utf8_string const& table, utf8_string const& columns, usize columnCount)
    : statement {db}
    , _onConflict(std::move(conflict))
    , _columnCount {columnCount}
{
    _sql = std::format(R"(INSERT INTO "{}"."{}" ({}))", schemaName, table, columns);
}

auto upsert_statement::query_string(usize columnCount, usize rowCount) const -> utf8_string
{
    auto const paramLine {"(" + helper::rep("?", columnCount, ", ") + ")"};
    auto const paramLines {helper::join(std::vector<utf8_string>(rowCount, paramLine), ", ")};
    return std::format("{} VALUES {}{};", _sql, paramLines, _onConflict);
}

////////////////////////////////////////////////////////////

delete_statement::delete_statement(database_view db, utf8_string const& schemaName, utf8_string const& table)
    : statement {db}
{
    // DELETE FROM table_name
    // WHERE [condition];
    _sql = std::format(R"(DELETE FROM "{}"."{}")", schemaName, table);
}

auto delete_statement::query_string() const -> utf8_string
{
    return std::format("{} WHERE {};", _sql, _where);
}
}

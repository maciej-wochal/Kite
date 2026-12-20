#pragma once

#include <Kite/Core.h>
#include <Kite/Sql.h>
#include <optional>

using namespace Kite;

namespace TestDb
{
    struct Group
    {
        int64 id = 0;
        String title;
        bool enabled = false;

        static Group fromSql(const SqlRecord& r)
        {
            return Group{r["id"].toLongLong(), r["title"].toString(), r["enabled"].toBool()};
        }
    };

    struct GroupPatch
    {
        std::optional<int64> id = std::nullopt;
        std::optional<String> title = std::nullopt;
        std::optional<bool> enabled = std::nullopt;

        List<Pair<StringView, Variant>> toFields() const
        {
            List<Pair<StringView, Variant>> out;
            if (id.has_value())
                out.append({"id", Variant(*id)});
            if (title.has_value())
                out.append({"title", Variant(*title)});
            if (enabled.has_value())
                out.append({"enabled", Variant(*enabled)});
            return out;
        }
    };

    struct GroupsTable : SqlTableBase<GroupsTable, Group, GroupPatch>
    {
        constexpr GroupsTable() noexcept : SqlTableBase("groups", "default") {}

        SqlColumn<int64> id{"id", "groups"};
        SqlColumn<String> title{"title", "groups"};
        SqlColumn<bool> enabled{"enabled", "groups"};
    };

    inline constexpr GroupsTable Groups{};

    struct Device
    {
        int64 id = 0;
        int64 groupId = 0;
        String name;
        int64 port = 0;
        bool active = false;

        static Device fromSql(const SqlRecord& r)
        {
            return Device{
                r["id"].toLongLong(),
                r["group_id"].toLongLong(),
                r["name"].toString(),
                r["port"].toLongLong(),
                r["active"].toBool()};
        }
    };

    struct DevicePatch
    {
        std::optional<int64> id = std::nullopt;
        std::optional<int64> groupId = std::nullopt;
        std::optional<String> name = std::nullopt;
        std::optional<int64> port = std::nullopt;
        std::optional<bool> active = std::nullopt;

        List<Pair<StringView, Variant>> toFields() const
        {
            List<Pair<StringView, Variant>> out;
            if (id.has_value())
                out.append({"id", Variant(*id)});
            if (groupId.has_value())
                out.append({"group_id", Variant(*groupId)});
            if (name.has_value())
                out.append({"name", Variant(*name)});
            if (port.has_value())
                out.append({"port", Variant(*port)});
            if (active.has_value())
                out.append({"active", Variant(*active)});
            return out;
        }
    };

    struct DevicesSelectBuilder : SqlSelectBuilder<Device, DevicesSelectBuilder>
    {
        using SqlSelectBuilder<Device, DevicesSelectBuilder>::SqlSelectBuilder;
        DevicesSelectBuilder& id() & { return column(SqlColumnRef{"devices", "id"}); }
        DevicesSelectBuilder id() && { return std::move(*this).column(SqlColumnRef{"devices", "id"}); }
        DevicesSelectBuilder& groupId() & { return column(SqlColumnRef{"devices", "group_id"}); }
        DevicesSelectBuilder groupId() && { return std::move(*this).column(SqlColumnRef{"devices", "group_id"}); }
        DevicesSelectBuilder& name() & { return column(SqlColumnRef{"devices", "name"}); }
        DevicesSelectBuilder name() && { return std::move(*this).column(SqlColumnRef{"devices", "name"}); }
        DevicesSelectBuilder& port() & { return column(SqlColumnRef{"devices", "port"}); }
        DevicesSelectBuilder port() && { return std::move(*this).column(SqlColumnRef{"devices", "port"}); }
        DevicesSelectBuilder& active() & { return column(SqlColumnRef{"devices", "active"}); }
        DevicesSelectBuilder active() && { return std::move(*this).column(SqlColumnRef{"devices", "active"}); }
    };

    struct DevicesInsertBuilder : SqlInsertBuilder<DevicesInsertBuilder>
    {
        using SqlInsertBuilder<DevicesInsertBuilder>::SqlInsertBuilder;
        DevicesInsertBuilder& id(int64 v) & { return field("id", Variant(v)); }
        DevicesInsertBuilder id(int64 v) && { return std::move(*this).field("id", Variant(v)); }
        DevicesInsertBuilder& groupId(int64 v) & { return field("group_id", Variant(v)); }
        DevicesInsertBuilder groupId(int64 v) && { return std::move(*this).field("group_id", Variant(v)); }
        DevicesInsertBuilder& name(String v) & { return field("name", Variant(std::move(v))); }
        DevicesInsertBuilder name(String v) && { return std::move(*this).field("name", Variant(std::move(v))); }
        DevicesInsertBuilder& port(int64 v) & { return field("port", Variant(v)); }
        DevicesInsertBuilder port(int64 v) && { return std::move(*this).field("port", Variant(v)); }
        DevicesInsertBuilder& active(bool v) & { return field("active", Variant(v)); }
        DevicesInsertBuilder active(bool v) && { return std::move(*this).field("active", Variant(v)); }
    };

    struct DevicesInsertBatch : SqlInsertBatch<DevicesInsertBatch>
    {
        using SqlInsertBatch<DevicesInsertBatch>::SqlInsertBatch;
        DevicesInsertBatch& id(int64 v) & { return field("id", Variant(v)); }
        DevicesInsertBatch id(int64 v) && { return std::move(*this).field("id", Variant(v)); }
        DevicesInsertBatch& groupId(int64 v) & { return field("group_id", Variant(v)); }
        DevicesInsertBatch groupId(int64 v) && { return std::move(*this).field("group_id", Variant(v)); }
        DevicesInsertBatch& name(String v) & { return field("name", Variant(std::move(v))); }
        DevicesInsertBatch name(String v) && { return std::move(*this).field("name", Variant(std::move(v))); }
        DevicesInsertBatch& port(int64 v) & { return field("port", Variant(v)); }
        DevicesInsertBatch port(int64 v) && { return std::move(*this).field("port", Variant(v)); }
        DevicesInsertBatch& active(bool v) & { return field("active", Variant(v)); }
        DevicesInsertBatch active(bool v) && { return std::move(*this).field("active", Variant(v)); }
    };

    struct DevicesUpdateBuilder : SqlUpdateBuilder<DevicesUpdateBuilder>
    {
        using SqlUpdateBuilder<DevicesUpdateBuilder>::SqlUpdateBuilder;
        DevicesUpdateBuilder& groupId(int64 v) & { return field("group_id", Variant(v)); }
        DevicesUpdateBuilder groupId(int64 v) && { return std::move(*this).field("group_id", Variant(v)); }
        DevicesUpdateBuilder& name(String v) & { return field("name", Variant(std::move(v))); }
        DevicesUpdateBuilder name(String v) && { return std::move(*this).field("name", Variant(std::move(v))); }
        DevicesUpdateBuilder& port(int64 v) & { return field("port", Variant(v)); }
        DevicesUpdateBuilder port(int64 v) && { return std::move(*this).field("port", Variant(v)); }
        DevicesUpdateBuilder& active(bool v) & { return field("active", Variant(v)); }
        DevicesUpdateBuilder active(bool v) && { return std::move(*this).field("active", Variant(v)); }
    };

    struct DevicesTable : SqlTableBase<DevicesTable, Device, DevicePatch>
    {
        using Base = SqlTableBase<DevicesTable, Device, DevicePatch>;
        using Base::select;
        using Base::insert;
        using Base::update;

        static StringList columnNames()
        {
            return {"id", "group_id", "name", "port", "active"};
        }

        constexpr DevicesTable() noexcept : Base("devices", "default") {}
        DevicesSelectBuilder select() const
        {
            return DevicesSelectBuilder(m_connectionName.toString(), m_tableName.toString(), {}, m_txSlot.get());
        }
        DevicesInsertBuilder insert() const
        {
            return DevicesInsertBuilder(m_connectionName.toString(), m_tableName.toString(), {}, m_txSlot.get());
        }
        DevicesInsertBatch rows() const noexcept
        {
            return DevicesInsertBatch{};
        }
        DevicesUpdateBuilder update() const
        {
            return DevicesUpdateBuilder(m_connectionName.toString(), m_tableName.toString(), {}, m_txSlot.get());
        }

        SqlColumn<int64> id{"id", "devices"};
        SqlColumn<int64> groupId{"group_id", "devices"};
        SqlColumn<String> name{"name", "devices"};
        SqlColumn<int64> port{"port", "devices"};
        SqlColumn<bool> active{"active", "devices"};
    };

    inline constexpr DevicesTable Devices{};
} // namespace TestDb

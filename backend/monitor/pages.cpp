#include "monitor.h"
#include <QJsonArray>
#include <QSqlQuery>
namespace Monitor {
namespace {
// 两次查询共用权限与日期条件。表名和列名来自内部常量，用户参数全部绑定。
template <class ToJson>
Result selectPage(const QSqlDatabase &db, Actor actor, Page page, bool events, ToJson toJson) {
    const QString table = events ? "events" : "recordings";
    const QString label = events ? "event" : "recording";
    const QString time = events ? "t.occurred_at" : "t.started_at";
    const QString fields =
        events ? "t.id,c.name,t.occurred_at,t.event_type,t.description,t.status,t.recording_id"
               : "t.id,c.name,t.started_at,t.ended_at,t.bytes,t.status";
    QString where = " WHERE 1=1";
    if (!actor.admin)
        where += " AND EXISTS(SELECT 1 FROM user_camera_permissions p WHERE p.user_id=:uid AND "
                 "p.camera_id=t.camera_id)";
    if (page.date.isValid()) where += " AND " + time + ">=:begin AND " + time + "<:end";
    QSqlQuery query(db);
    auto bind = [&]() {
        if (!actor.admin) query.bindValue(":uid", actor.userId);
        if (page.date.isValid()) {
            query.bindValue(":begin", page.date.toString(Qt::ISODate) + " 00:00:00");
            query.bindValue(":end", page.date.addDays(1).toString(Qt::ISODate) + " 00:00:00");
        }
    };
    query.prepare("SELECT COUNT(*) FROM " + table + " t" + where);
    bind();
    if (!query.exec() || !query.next()) return fail(label + " count failed", 500);
    const int total = query.value(0).toInt();
    const int pages = qMax(1, (total + page.size - 1) / page.size);
    const int number = qMin(page.page, pages);
    query.finish();
    const QString join = events ? " LEFT JOIN " : " JOIN ";
    query.prepare("SELECT " + fields + " FROM " + table + " t" + join + "cameras c ON c.id=t.camera_id" +
                  where + " ORDER BY " + time + " DESC,t.id DESC LIMIT :size OFFSET :offset");
    bind();
    query.bindValue(":size", page.size);
    query.bindValue(":offset", (number - 1) * page.size);
    if (!query.exec()) return fail(events ? "event query failed" : "recording list failed", 500);
    QJsonArray rows;
    while (query.next())
        rows.append(toJson(query));
    return reply({{table, rows}, {"total", total}, {"page", number}, {"pages", pages}});
}
} // namespace
Result Repository::events(Page page) const {
    return selectPage(db, actor, page, true, [](const QSqlQuery &query) {
        return QJsonObject{{"id", query.value(0).toString()},
                           {"cameraName", query.value(1).toString()},
                           {"occurredAt", query.value(2).toDateTime().toString("yyyy-MM-dd HH:mm:ss.zzz")},
                           {"type", query.value(3).toString()},
                           {"description", query.value(4).toString()},
                           {"status", query.value(5).toString()},
                           {"recordingId", query.value(6).isNull() ? QString() : query.value(6).toString()}};
    });
}
Result Repository::recordings(Page page) const {
    return selectPage(db, actor, page, false, [](const QSqlQuery &auth) {
        return QJsonObject{{"id", auth.value(0).toString()},
                           {"cameraName", auth.value(1).toString()},
                           {"startedAt", auth.value(2).toDateTime().toString("yyyy-MM-dd HH:mm:ss.zzz")},
                           {"endedAt", auth.value(3).toDateTime().toString("yyyy-MM-dd HH:mm:ss.zzz")},
                           {"bytes", double(auth.value(4).toLongLong())},
                           {"status", auth.value(5).toString()}};
    });
}
} // namespace Monitor

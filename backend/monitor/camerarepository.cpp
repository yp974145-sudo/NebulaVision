#include "monitor.h"
#include <QJsonArray>
#include <QSqlQuery>
#include <QUuid>
namespace Monitor {
bool Repository::permitted(qint64 camera) const {
    if (actor.admin) return true;
    QSqlQuery query(db);
    query.prepare("SELECT 1 FROM user_camera_permissions WHERE user_id=? AND camera_id=?");
    query.addBindValue(actor.userId);
    query.addBindValue(camera);
    return query.exec() && query.next();
}
bool Repository::exists(qint64 camera) const {
    QSqlQuery query(db);
    query.prepare("SELECT 1 FROM cameras WHERE id=?");
    query.addBindValue(camera);
    return query.exec() && query.next();
}
std::optional<Camera> Repository::cameraById(qint64 id) const {
    QSqlQuery query(db);
    query.prepare("SELECT camera_key,source_type,stream_url,enabled FROM cameras WHERE id=?");
    query.addBindValue(id);
    if (!query.exec() || !query.next()) return std::nullopt;
    return Camera{query.value(0).toString(), query.value(1).toString(), query.value(2).toString(),
                  query.value(3).toBool()};
}
QString Repository::registerDevice(const QString &name, const QString &type, const QString &source,
                                   const QString &sourceKey) {
    QSqlQuery auth(db);
    auth.prepare("INSERT INTO cameras(camera_key,name,stream_url,enabled,source_type,source_key) VALUES "
                 "(?,?,?,1,?,?) ON DUPLICATE KEY UPDATE id=LAST_INSERT_ID(id)");
    auth.addBindValue("cam-" + QUuid::createUuid().toString(QUuid::WithoutBraces));
    auth.addBindValue(name);
    auth.addBindValue(source);
    auth.addBindValue(type);
    auth.addBindValue(sourceKey);

    if (!auth.exec()) return {};
    return auth.lastInsertId().toString();
}
Result Repository::cameras() const {
    QSqlQuery query(db);
    QString sql = "SELECT id,name,enabled,source_type,source_key FROM cameras c";
    if (!actor.admin)
        sql +=
            " WHERE EXISTS(SELECT 1 FROM user_camera_permissions p WHERE p.user_id=? AND p.camera_id=c.id)";
    query.prepare(sql + " ORDER BY id");
    if (!actor.admin) query.addBindValue(actor.userId);
    if (!query.exec()) return fail("camera query failed", 500);
    QJsonArray rows;
    while (query.next())
        rows.append(QJsonObject{{"id", query.value(0).toString()},
                                {"name", query.value(1).toString()},
                                {"enabled", query.value(2).toBool()},
                                {"sourceType", query.value(3).toString()},
                                {"sourceKey", query.value(4).toString()}});
    return reply({{"cameras", rows}});
}
} // namespace Monitor

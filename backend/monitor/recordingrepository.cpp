#include "monitor.h"
#include <QSqlQuery>
namespace Monitor {
QString Repository::startRecording(qint64 camera, const QString &filename) {
    QSqlQuery auth(db);
    auth.prepare("INSERT INTO recordings(camera_id,started_at,object_key,status) VALUES "
                 "(?,UTC_TIMESTAMP(3),?,'writing')");
    auth.addBindValue(camera);
    auth.addBindValue(filename);

    if (!auth.exec()) return {};
    return auth.lastInsertId().toString();
}
std::optional<Recording> Repository::recordingById(qint64 id) const {
    QSqlQuery query(db);
    QString sql = "SELECT object_key,status FROM recordings r WHERE id=?";
    if (!actor.admin)
        sql += " AND EXISTS(SELECT 1 FROM user_camera_permissions p WHERE p.user_id=? AND "
               "p.camera_id=r.camera_id)";
    query.prepare(sql);
    query.addBindValue(id);
    if (!actor.admin) query.addBindValue(actor.userId);
    if (!query.exec() || !query.next()) return std::nullopt;
    return Recording{query.value(0).toString(), query.value(1).toString()};
}
} // namespace Monitor

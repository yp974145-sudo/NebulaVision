#include "monitor.h"
#include <QDebug>
#include <QSqlQuery>
namespace Monitor {
Result Repository::saveGesture(qint64 camera, const QString &eventKey, double confidence,
                               const QDateTime &occurred) {
    QSqlQuery auth(db);
    const qint64 userId = actor.userId;
    const QString stamp = occurred.toString("yyyy-MM-dd HH:mm:ss.zzz");
    // 事件、审计和回执一起成功或一起撤销，避免界面看到半条入库结果。
    if (!db.transaction()) return fail("transaction unavailable", 500);
    auto abort = [&](int code) {
        auth.finish();
        db.rollback();
        return fail("event save failed", code);
    };
    // 按摄像头加行锁，让同一设备的并发上报依次检查10秒合并规则。
    auth.prepare("SELECT enabled FROM cameras WHERE id=? FOR UPDATE");
    auth.addBindValue(camera);
    if (!auth.exec() || !auth.next()) return abort(404);
    if (!auth.value(0).toBool()) return abort(409);
    auth.finish();
    auth.prepare("SELECT event_id,camera_id,actor_id FROM live_event_receipts WHERE request_key=?");
    auth.addBindValue(eventKey);
    if (!auth.exec()) return abort(500);
    if (auth.next()) {
        QString id = auth.value(0).toString();
        if (auth.value(1).toLongLong() != camera || auth.value(2).toLongLong() != userId) return abort(409);
        auth.finish();
        if (!db.commit()) return abort(500);
        return reply(QJsonObject{{"id", id}, {"reused", true}});
    }
    auto receipt = [&](const QString &id) {
        auth.finish();
        auth.prepare(
            "INSERT INTO live_event_receipts(request_key,event_id,camera_id,actor_id) VALUES (?,?,?,?)");
        auth.addBindValue(eventKey);
        auth.addBindValue(id);
        auth.addBindValue(camera);
        auth.addBindValue(userId);
        return auth.exec();
    };
    auth.finish();
    auth.prepare("SELECT id FROM events WHERE camera_id=? AND event_type='gesture_open_palm' AND "
                 "occurred_at>? AND occurred_at<? ORDER BY id DESC LIMIT 1");
    auth.addBindValue(camera);
    auth.addBindValue(occurred.addSecs(-10).toString("yyyy-MM-dd HH:mm:ss.zzz"));
    auth.addBindValue(occurred.addSecs(10).toString("yyyy-MM-dd HH:mm:ss.zzz"));
    if (!auth.exec()) return abort(500);
    if (auth.next()) {
        QString id = auth.value(0).toString();
        if (!receipt(id)) return abort(500);
        auth.finish();
        if (!db.commit()) return abort(500);
        return reply(QJsonObject{{"id", id}, {"reused", true}});
    }
    auth.finish();
    auth.prepare("INSERT INTO "
                 "events(event_key,camera_id,occurred_at,event_type,description,confidence,model_version,"
                 "status) VALUES (?,?,?,'gesture_open_palm',?,?,?,'new')");
    auth.addBindValue("live:" + eventKey);
    auth.addBindValue(camera);
    auth.addBindValue(stamp);
    auth.addBindValue("客户端实时模型上报：张开手掌连续3次，置信度达到0.60；录像尚未关联。");
    auth.addBindValue(confidence);
    auth.addBindValue("mediapipe-gesture-v1");
    if (!auth.exec()) return abort(500);
    QString id = auth.lastInsertId().toString();
    auth.finish();
    auth.prepare("INSERT INTO audit_logs(actor_id,action,resource_type,resource_id) VALUES "
                 "(?,'report_gesture','event',?)");
    auth.addBindValue(userId);
    auth.addBindValue(id);
    if (!auth.exec()) return abort(500);
    auth.finish();
    if (!receipt(id)) return abort(500);
    auth.finish();
    if (!db.commit()) return abort(500);
    qInfo().noquote() << "gesture_event_saved camera=" << camera << " event=" << id;
    return reply(QJsonObject{{"id", id}, {"reused", false}}, 201);
}

std::optional<ClipReceipt> Repository::receipt(const QString &eventKey) const {
    QSqlQuery auth(db);
    auth.prepare("SELECT e.id,e.camera_id,e.recording_id,r.actor_id FROM live_event_receipts r JOIN events e "
                 "ON e.id=r.event_id JOIN cameras c ON c.id=e.camera_id WHERE r.request_key=? AND "
                 "e.event_type='gesture_open_palm' AND c.enabled=1");
    auth.addBindValue(eventKey);

    if (!auth.exec() || !auth.next()) return std::nullopt;
    return ClipReceipt{auth.value(0).toString(), auth.value(1).toString(), auth.value(2).toString(),
                       auth.value(3).toLongLong()};
}
Result Repository::attachClip(const QString &event, const QString &filename, qint64 bytes, int pre,
                              int actual) {
    QSqlQuery auth(db);
    const qint64 userId = actor.userId;
    QString existing;
    if (!db.transaction()) {
        return fail("transaction unavailable", 500);
    }
    auto abortClip = [&]() {
        auth.finish();
        db.rollback();
        return fail("clip save failed", 500);
    };
    auth.prepare("SELECT recording_id FROM events WHERE id=? FOR UPDATE");
    auth.addBindValue(event);
    if (!auth.exec() || !auth.next()) return abortClip();
    existing = auth.value(0).toString();
    auth.finish();
    if (existing.toLongLong() > 0) {
        db.rollback();
        return reply(QJsonObject{{"recordingId", existing}, {"reused", true}});
    }
    auth.prepare("INSERT INTO recordings(camera_id,started_at,ended_at,object_key,status,bytes) SELECT "
                 "camera_id,TIMESTAMPADD(MICROSECOND,?,occurred_at),TIMESTAMPADD(MICROSECOND,?,occurred_at),?"
                 ",'ready',? FROM events WHERE id=?");
    auth.addBindValue(-pre * 200000);
    auth.addBindValue((actual - pre) * 200000);
    auth.addBindValue(filename);
    auth.addBindValue(bytes);
    auth.addBindValue(event);
    if (!auth.exec()) return abortClip();
    QString recording = auth.lastInsertId().toString();
    auth.finish();
    auth.prepare(
        "UPDATE events SET recording_id=?,description='客户端手势异常；已关联自动保存短片' WHERE id=?");
    auth.addBindValue(recording);
    auth.addBindValue(event);
    if (!auth.exec()) return abortClip();
    auth.finish();
    auth.prepare("INSERT INTO audit_logs(actor_id,action,resource_type,resource_id) VALUES "
                 "(?,'save_alert_clip','recording',?)");
    auth.addBindValue(userId);
    auth.addBindValue(recording);
    if (!auth.exec()) return abortClip();
    auth.finish();
    if (!db.commit()) return abortClip();
    return reply(QJsonObject{{"recordingId", recording}, {"reused", false}}, 201);
}
} // namespace Monitor

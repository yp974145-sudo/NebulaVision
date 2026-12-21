#include "../redisclient.h"
#include "monitor.h"
#include <QCryptographicHash>
#include <QJsonArray>
#include <QRegularExpression>
#include <QUrl>
namespace Monitor {
Result Service::registerDevice(const QJsonObject &body) {
    if (!actor.admin) return fail("admin required", 403);
    QString type = body.value("sourceType").toString(), name = body.value("name").toString().trimmed();
    QString source = body.value("url").toString(), sourceKey = body.value("sourceKey").toString();
    if (name.isEmpty() || name.size() > 128 || (type != "local" && type != "rtsp"))
        return fail("invalid device", 400);
    if (type == "local") {
        if (!QRegularExpression("^[a-f0-9]{64}$").match(sourceKey).hasMatch())
            return fail("invalid source key", 400);
        source.clear();
    } else {
        QUrl url(source);
        if (source.size() > 1024 || !url.isValid() || url.host().isEmpty() ||
            (url.scheme() != "rtsp" && url.scheme() != "rtsps"))
            return fail("invalid RTSP URL", 400);
        sourceKey = QString::fromLatin1(
            QCryptographicHash::hash(source.toUtf8(), QCryptographicHash::Sha256).toHex());
    }

    const QString id = repo.registerDevice(name, type, source, sourceKey);
    if (id.isEmpty()) return fail("device insert failed", 500);
    return reply({{"id", id}, {"sourceType", type}}, 201);
}
Result Service::camera(qint64 id, bool direct) {
    if (!direct) {
        if (!repo.exists(id)) return fail("camera not found", 404);
        if (!repo.permitted(id)) return fail("camera forbidden", 403);
        return reply({{"id", QString::number(id)}});
    }
    const auto device = repo.cameraById(id);
    if (!device) return fail("camera missing", 404);
    if (!repo.permitted(id)) return fail("camera forbidden", 403);
    if (!device->enabled) return fail("camera disabled", 409);
    if (device->type != "rtsp") return fail("not a direct RTSP device", 400);
    return reply({{"url", device->url}, {"sourceType", device->type}});
}
Result Service::heartbeat(const QJsonObject &body) {
    if (!actor.admin) return fail("heartbeat admin required", 403);
    const qint64 camera = body.value("cameraId").toString().toLongLong();
    const int ttl = body.value("ttl").toInt(6);
    if (camera <= 0 || ttl < 2 || ttl > 60) return fail("invalid heartbeat", 400);
    if (!repo.exists(camera)) return fail("camera missing", 404);
    const int redisPort = config.value("redis_port").toInt(16379);
    bool ok = false;
    RedisClient::command(redisPort,
                         QStringList() << "SET" << QString("nv:camera:%1").arg(camera) << "online" << "EX"
                                       << QString::number(ttl),
                         &ok);
    if (!ok) return fail("heartbeat storage unavailable", 503);
    return reply(QJsonObject{{"status", "online"}, {"ttl", ttl}});
}
Result Service::cameras() {
    auto result = repo.cameras();
    if (result.status != 200) return result;
    QJsonArray rows;
    const int redisPort = config.value("redis_port").toInt(16379);
    const auto devices = result.data.value("cameras").toArray();
    QStringList keys;
    for (const auto &device : devices)
        keys.append("nv:camera:" + device.toObject().value("id").toString());
    const auto states = RedisClient::presence(redisPort, keys);
    using Presence = RedisClient::Presence;
    for (qsizetype i = 0; i < devices.size(); ++i) {
        auto camera = devices[i].toObject();
        const auto state = states[i];
        camera["status"] = state == Presence::Unknown ? "unknown" :
                           state == Presence::Online ? "online" : "offline";
        camera["statusSource"] = state == Presence::Unknown ? "unavailable" : "redis";
        rows.append(camera);
    }
    return reply({{"cameras", rows}});
}
} // namespace Monitor

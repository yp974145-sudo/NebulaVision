#include "../mediaadapter.h"
#include "../recorder.h"
#include "monitor.h"
#include <QDir>
#include <QFileInfo>
#include <QUuid>
namespace Monitor {
Result Service::capture(const QJsonObject &body, const QString &key) {
    if (!actor.admin) return fail("recording admin required", 403);
    bool valid = false;
    qint64 camera = body.value("cameraId").toString().toLongLong(&valid);
    int seconds = body.value("seconds").toInt(4);
    if (!valid || camera <= 0 || seconds < 2 || seconds > 30) return fail("invalid capture", 400);

    const auto device = repo.cameraById(camera);
    if (!device) return fail("camera missing", 404);
    if (!device->enabled) return fail("camera disabled", 409);
    if (device->type == "local") return fail("local recording requires client capture", 409);
    const QString stream = device->key;
    QDateTime expires = QDateTime::currentDateTimeUtc().addSecs(120);
    QJsonObject claims{{"session", key},
                       {"cameraId", QString::number(camera)},
                       {"path", stream},
                       {"action", "read"},
                       {"expires", double(expires.toSecsSinceEpoch())}};
    QString url = "rtsp://127.0.0.1:18554/" + stream +
                  "?token=" + MediaAdapter::sign(claims, config.value("media_secret").toString());
    if (device->type == "rtsp") url = device->url;
    QString filename = QUuid::createUuid().toString(QUuid::WithoutBraces) + ".mp4";

    const QString id = repo.startRecording(camera, filename);
    if (id.isEmpty()) return fail("recording insert failed", 500);
    Recorder::start(config, id, filename, url, seconds);
    return reply(QJsonObject{{"id", id}, {"status", "writing"}}, 202);
}

Result Service::file(qint64 id) {
    const auto item = repo.recordingById(id);
    if (!item) return fail("recording missing or forbidden", 404);
    if (item->status != "ready") return fail("recording not ready", 409);
    const QString filename = item->filename;
    if (QFileInfo(filename).fileName() != filename) return fail("invalid storage key", 500);
    QString path = QDir(config.value("recording_root").toString()).filePath(filename);
    QFileInfo file(path);
    if (!file.isFile()) return fail("recording file missing", 410);
    if (file.size() > 64 * 1024 * 1024) return fail("recording exceeds development download limit", 413);

    return {{}, 200, path};
}
} // namespace Monitor

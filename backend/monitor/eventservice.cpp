#include "monitor.h"
#include <QDir>
#include <QFile>
#include <QProcess>
#include <QRegularExpression>
#include <QScopeGuard>
#include <QSemaphore>
#include <QUuid>
namespace Monitor {
Result Service::gesture(const QJsonObject &body) {
    bool valid = false;
    qint64 camera = body.value("cameraId").toString().toLongLong(&valid);
    QString eventKey = body.value("eventKey").toString();
    double confidence = body.value("confidence").toDouble(-1);
    if (!valid || camera <= 0 || !QRegularExpression("^[a-f0-9-]{36}$").match(eventKey).hasMatch() ||
        !qIsFinite(confidence) || confidence < .6 || confidence > 1 ||
        body.value("gesture").toString() != "Open_Palm" || body.value("consecutive").toInt() < 3)
        return fail("invalid gesture event", 400);

    if (!repo.permitted(camera)) return fail("camera forbidden", 403);
    // 补报必须属于当前会话。用原始时间归档，防止重启时误合并到刚发生的新告警。
    if (body.contains("actorId") && body.value("actorId").toString() != QString::number(actor.userId))
        return fail("gesture owner mismatch", 403);
    QDateTime occurred = QDateTime::currentDateTimeUtc();
    if (body.contains("capturedAt")) {
        const auto captured = QDateTime::fromString(body.value("capturedAt").toString(), Qt::ISODateWithMs);
        if (!captured.isValid() || captured.timeSpec() != Qt::UTC || captured > occurred.addSecs(60) ||
            captured.date().year() < 2000)
            return fail("invalid capture time", 400);
        occurred = captured;
    }

    return repo.saveGesture(camera, eventKey, confidence, occurred);
}
Result Service::clip(const QJsonObject &body) {
    QString eventKey = body.value("eventKey").toString();
    int pre = body.value("preFrames").toInt(-1), frames = body.value("frames").toInt();
    if (!QRegularExpression("^[a-f0-9-]{36}$").match(eventKey).hasMatch() || pre < 0 || pre > 15 ||
        frames < 5 || frames > 40 || pre > frames)
        return fail("invalid clip", 400);

    const auto receipt = repo.receipt(eventKey);
    if (!receipt) return fail("event receipt missing", 404);
    if (receipt->actor != actor.userId) return fail("clip owner forbidden", 403);
    if (!repo.permitted(receipt->camera.toLongLong())) return fail("camera forbidden", 403);
    const QString existing = receipt->existing;
    if (existing.toLongLong() > 0) return reply(QJsonObject{{"recordingId", existing}, {"reused", true}});
    static QSemaphore clipSlots(2);
    if (!clipSlots.tryAcquire()) return fail("clip encoder busy", 429);
    auto releaseSlot = qScopeGuard([]() { clipSlots.release(); });
    QString encoded = body.value("video").toString();
    if (encoded.size() > 16 * 1024 * 1024) return fail("clip too large", 413);
    QByteArray video = QByteArray::fromBase64(encoded.toLatin1(), QByteArray::AbortOnBase64DecodingErrors);
    if (video.size() < 100 || video.size() > 12 * 1024 * 1024) return fail("invalid clip data", 400);
    QDir storage(config.value("recording_root").toString());
    if (!storage.mkpath(".")) return fail("storage unavailable", 503);
    QString filename = QUuid::createUuid().toString(QUuid::WithoutBraces) + ".mp4",
            destination = storage.filePath(filename), input = destination + ".upload.mp4";
    QFile file(input);
    if (!file.open(QIODevice::WriteOnly) || file.write(video) != video.size()) {
        file.close();
        QFile::remove(input);
        return fail("storage write failed", 503);
    }
    file.close();
    // 不直接信任上传的MP4：限时解码并重封片，只发布真正可读的视频。
    QProcess encoder;
    encoder.setStandardErrorFile(QProcess::nullDevice());
    encoder.start(config.value("ffmpeg").toString(), {"-hide_banner", "-loglevel",
                                                      "error",        "-nostdin",
                                                      "-y",           "-i",
                                                      input,          "-an",
                                                      "-vf",          "fps=5,scale=640:360",
                                                      "-frames:v",    QString::number(frames),
                                                      "-t",           "8",
                                                      "-c:v",         "libx264",
                                                      "-preset",      "veryfast",
                                                      "-pix_fmt",     "yuv420p",
                                                      "-movflags",    "+faststart",
                                                      "-progress",    "pipe:1",
                                                      destination});
    bool done = encoder.waitForStarted(3000) && encoder.waitForFinished(15000);
    if (!done) {
        encoder.kill();
        encoder.waitForFinished(1000);
    }
    QFile::remove(input);
    int actual = 0;
    for (const auto &line : encoder.readAllStandardOutput().split('\n'))
        if (line.startsWith("frame=")) actual = line.mid(6).trimmed().toInt();
    if (!done || encoder.exitCode() != 0 || actual < 5 || actual < pre || !QFileInfo(destination).size()) {
        QFile::remove(destination);
        return fail("clip decode failed", 422);
    }

    const Result result =
        repo.attachClip(receipt->event, filename, QFileInfo(destination).size(), pre, actual);
    // 本请求未取得关联权时清理自己的文件，不动已关联的录像。
    if (result.status != 201) QFile::remove(destination);
    return result;
}
} // namespace Monitor

#pragma once
#include <QDateTime>
#include <QJsonObject>
#include <QSqlDatabase>
#include <optional>

namespace Monitor {
struct Actor {
    qint64 userId;
    bool admin;
};
struct Page {
    int page = 1, size = 10;
    QDate date;
};
struct Result {
    QJsonObject data;
    int status = 200;
    QString file;
};
inline Result reply(const QJsonObject &data, int status = 200) { return {data, status, {}}; }
inline Result fail(const QString &error, int status) { return reply({{"error", error}}, status); }

struct Camera {
    QString key, type, url;
    bool enabled;
};
struct ClipReceipt {
    QString event, camera, existing;
    qint64 actor;
};
struct Recording {
    QString filename, status;
};

// 每个请求独占一个仓库实例，事务和查询始终使用请求所在工作线程的连接。
class Repository {
  public:
    Repository(QSqlDatabase db, Actor actor) : db(db), actor(actor) {}
    bool permitted(qint64 camera) const;
    bool exists(qint64 camera) const;
    std::optional<Camera> cameraById(qint64 camera) const;
    QString registerDevice(const QString &name, const QString &type, const QString &source,
                           const QString &sourceKey);
    Result cameras() const;
    Result events(Page page) const;
    Result recordings(Page page) const;
    Result saveGesture(qint64 camera, const QString &eventKey, double confidence, const QDateTime &occurred);
    std::optional<ClipReceipt> receipt(const QString &eventKey) const;
    Result attachClip(const QString &event, const QString &filename, qint64 bytes, int pre, int actual);
    QString startRecording(qint64 camera, const QString &filename);
    std::optional<Recording> recordingById(qint64 id) const;

  private:
    QSqlDatabase db;
    Actor actor;
};

class Service {
  public:
    Service(QSqlDatabase db, Actor actor, const QJsonObject &config)
        : repo(db, actor), actor(actor), config(config) {}
    Result cameras();
    Result camera(qint64 id, bool direct);
    Result registerDevice(const QJsonObject &body);
    Result heartbeat(const QJsonObject &body);
    Result gesture(const QJsonObject &body);
    Result clip(const QJsonObject &body);
    Result capture(const QJsonObject &body, const QString &sessionKey);
    Result file(qint64 id);
    Result events(Page page) { return repo.events(page); }
    Result recordings(Page page) { return repo.recordings(page); }

  private:
    Repository repo;
    Actor actor;
    QJsonObject config;
};
} // namespace Monitor

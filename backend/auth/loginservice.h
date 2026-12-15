#pragma once
#include <QDateTime>
#include <QHash>
#include <QMutex>
#include <QString>

class UserRepository;

struct LoginResult {
    enum Status { Success, RateLimited, Unavailable, InvalidCredentials, CapacityReached };
    Status status;
    qint64 userId = 0;
    QString token;
    int expiresIn = 0;
};

struct Session {
    qint64 userId = 0;
    QDateTime expires;
};

class LoginService {
public:
    explicit LoginService(int seconds) : ttl(qBound(2, seconds, 86400)) {}
    LoginResult login(const UserRepository &users, const QString &username, const QString &password);
    static QString sessionKey(const QString &token);
    // 返回副本，不把容器内的引用传给其他工作线程。注销时在同一把锁内取出并删除。
    Session session(const QString &key, bool revoke = false);
private:
    bool allowAttempt(const QString &username);
    const int ttl;
    QMutex mutex;
    QHash<QString, QPair<int, qint64>> attempts;
    QHash<QString, Session> sessions;
};

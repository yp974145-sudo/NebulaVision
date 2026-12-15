#include "loginservice.h"
#include "userrepository.h"
#include <QCryptographicHash>
#include <QPasswordDigestor>
#include <QRandomGenerator>

namespace {
bool matchesPassword(const QString &password, const QString &stored)
{
    const QStringList parts = stored.split('$');
    const bool validFormat = parts.size() == 4 && parts[0] == "pbkdf2_sha256" && parts[1] == "200000";
    // 用户不存在时也执行相同的派生过程。
    const QByteArray salt = validFormat ? QByteArray::fromBase64(parts[2].toLatin1()) : QByteArray(16, 'x');
    const QByteArray expected = validFormat ? QByteArray::fromBase64(parts[3].toLatin1()) : QByteArray(32, 'x');
    const QByteArray derived = QPasswordDigestor::deriveKeyPbkdf2(
        QCryptographicHash::Sha256, password.toUtf8(), salt, 200000, 32);
    unsigned difference = unsigned(derived.size() ^ expected.size());
    for (qsizetype i = 0; i < qMin(derived.size(), expected.size()); ++i)
        difference |= unsigned(uchar(derived[i]) ^ uchar(expected[i]));
    return validFormat && difference == 0;
}
}

bool LoginService::allowAttempt(const QString &username)
{
    QMutexLocker lock(&mutex);
    const qint64 now = QDateTime::currentSecsSinceEpoch();
    if (attempts.size() > 2048) attempts.clear();
    auto &attempt = attempts[username];
    if (now - attempt.second > 60) attempt = {0, now};
    return ++attempt.first <= 10;
}

QString LoginService::sessionKey(const QString &token)
{
    return QString::fromLatin1(QCryptographicHash::hash(token.toUtf8(), QCryptographicHash::Sha256).toHex());
}

Session LoginService::session(const QString &key, bool revoke)
{
    QMutexLocker lock(&mutex);
    const Session current = sessions.value(key);
    if (revoke || current.expires < QDateTime::currentDateTimeUtc()) sessions.remove(key);
    return current;
}

LoginResult LoginService::login(const UserRepository &users, const QString &username, const QString &password)
{
    if (!allowAttempt(username)) return {LoginResult::RateLimited};
    LoginUser user;
    if (!users.findForLogin(username, user)) return {LoginResult::Unavailable};
    if (!matchesPassword(password, user.passwordHash) || !user.active)
        return {LoginResult::InvalidCredentials};

    QByteArray random(32, 0);
    for (char &byte : random) byte = char(QRandomGenerator::system()->generate() & 255);
    const QString token = QString::fromLatin1(random.toBase64(QByteArray::Base64UrlEncoding | QByteArray::OmitTrailingEquals));
    const QString key = sessionKey(token);
    {
        // 锁只保护共享状态。查库和密码派生不占用这把锁。
        QMutexLocker lock(&mutex);
        const auto now = QDateTime::currentDateTimeUtc();
        for (auto it = sessions.begin(); it != sessions.end();) {
            if (it.value().expires < now) it = sessions.erase(it);
            else ++it;
        }
        if (sessions.size() >= 1024) return {LoginResult::CapacityReached};
        sessions.insert(key, {user.id, now.addSecs(ttl)});
    }
    users.recordLogin(user.id);
    return {LoginResult::Success, user.id, token, ttl};
}

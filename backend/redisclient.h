#pragma once
#include <QStringList>
#include <QVariant>

class RedisClient {
public:
    static QVariant command(int port, const QStringList &arguments, bool *ok);
    enum class Presence { Unknown, Offline, Online };
    // One request-scoped TCP connection. Results follow the input key order.
    static QList<Presence> presence(int port, const QStringList &keys);
};

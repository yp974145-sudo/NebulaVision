#include "redisclient.h"
#include <QDeadlineTimer>
#include <QTcpSocket>
#include <algorithm>

namespace {
constexpr int MaxHeader = 128;
constexpr int MaxBulk = 1024 * 1024;
constexpr int Batch = 128;

void encode(QByteArray &out, const QStringList &args) {
    out += '*' + QByteArray::number(args.size()) + "\r\n";
    for (const QString &arg : args) {
        const auto bytes = arg.toUtf8();
        out += '$' + QByteArray::number(bytes.size()) + "\r\n";
        out += bytes;
        out += "\r\n";
    }
}

enum class Kind { Invalid, Error, Integer, Simple, Bulk, Null };
struct Reply {
    Kind kind = Kind::Invalid;
    QVariant value;
};

// Blocking only in a request worker. A single deadline covers all fragments and batches.
class Session {
    QTcpSocket socket;
    QDeadlineTimer deadline{1100};
    QByteArray buffer;
    qsizetype cursor = 0;

    bool receive() {
        if (deadline.hasExpired()) return false;
        if (!socket.bytesAvailable() && !socket.waitForReadyRead(int(deadline.remainingTime())))
            return false;
        const auto bytes = socket.read(16384);
        buffer += bytes;
        return !bytes.isEmpty();
    }

public:
    bool open(int port) {
        if (port < 1 || port > 65535) return false;
        socket.setReadBufferSize(65536);
        socket.connectToHost(QHostAddress::LocalHost, quint16(port));
        return socket.waitForConnected(300);
    }

    bool sendCommands(const QByteArray &bytes) {
        if (deadline.hasExpired() || socket.write(bytes) != bytes.size()) return false;
        while (socket.bytesToWrite() > 0) {
            if (deadline.hasExpired() || !socket.waitForBytesWritten(int(deadline.remainingTime())))
                return false;
        }
        return true;
    }

    Reply next(int limit = MaxBulk) {
        if (deadline.hasExpired()) return {};
        if (cursor >= 16384) {
            buffer.remove(0, cursor);
            cursor = 0;
        }
        qsizetype end;
        while ((end = buffer.indexOf('\n', cursor)) < 0) {
            if (buffer.size() - cursor > MaxHeader || !receive()) return {};
        }
        if (end - cursor < 2 || end - cursor > MaxHeader || buffer[end - 1] != '\r')
            return {};
        const char type = buffer[cursor];
        const auto field = buffer.mid(cursor + 1, end - cursor - 2);
        cursor = end + 1;
        if (field.contains('\r')) return {};
        if (type == '-') return {Kind::Error, {}};
        if (type == '+') return {Kind::Simple, QString::fromUtf8(field)};
        if (type != ':' && type != '$') return {};
        bool valid = false;
        const qint64 number = field.toLongLong(&valid);
        if (!valid || QByteArray::number(number) != field) return {};
        if (type == ':') return {Kind::Integer, number};
        if (number == -1) return {Kind::Null, {}};
        if (number < 0 || number > limit) return {};
        while (buffer.size() - cursor < number + 2)
            if (!receive()) return {};
        const auto start = cursor;
        cursor += number + 2;
        if (buffer[cursor - 2] != '\r' || buffer[cursor - 1] != '\n') return {};
        return {Kind::Bulk, QString::fromUtf8(buffer.constData() + start, number)};
    }
};
} // namespace

QVariant RedisClient::command(int port, const QStringList &args, bool *ok) {
    if (!ok) return {};
    *ok = false;
    Session session;
    if (args.isEmpty() || !session.open(port)) return {};
    QByteArray request;
    encode(request, args);
    // Never replay EVAL or other writes after an ambiguous disconnect.
    if (!session.sendCommands(request)) return {};
    const Reply reply = session.next();
    *ok = reply.kind != Kind::Invalid && reply.kind != Kind::Error;
    return reply.value;
}

QList<RedisClient::Presence> RedisClient::presence(int port, const QStringList &keys) {
    QList<Presence> result(keys.size(), Presence::Unknown);
    if (keys.isEmpty()) return result;
    Session session;
    if (!session.open(port)) return result;
    for (qsizetype first = 0; first < keys.size(); first += Batch) {
        const auto end = std::min(keys.size(), first + Batch);
        QByteArray request;
        for (auto i = first; i < end; ++i)
            encode(request, {"GET", keys[i]});
        if (!session.sendCommands(request)) break;
        for (auto i = first; i < end; ++i) {
            const Reply reply = session.next(64);
            if (reply.kind == Kind::Invalid) return result; // no safe resynchronization
            if (reply.kind == Kind::Null) result[i] = Presence::Offline;
            if (reply.kind == Kind::Bulk && reply.value.toString() == "online")
                result[i] = Presence::Online;
        }
    }
    return result;
}

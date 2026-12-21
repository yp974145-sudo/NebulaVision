#include "backend/redisclient.h"
#include "backend/detectionpool.h"
#include <QCoreApplication>
#include <QJsonArray>
#include <QSemaphore>
#include <QFile>
#include <QJsonDocument>
#include <QTcpServer>
#include <QTcpSocket>
#include <QThread>
#include <atomic>
#include <future>

#define CHECK(x) do { if (!(x)) qFatal("Failed at line %d: %s", __LINE__, #x); } while (0)
using P = RedisClient::Presence;

static void expectBytes(QTcpSocket &socket, const QByteArray &expected) {
    while (socket.bytesAvailable() < expected.size())
        CHECK(socket.waitForReadyRead(2000));
    CHECK(socket.read(expected.size()) == expected);
}

static void sendBytes(QTcpSocket &socket, const QByteArray &bytes) {
    CHECK(socket.write(bytes) == bytes.size());
    while (socket.bytesToWrite()) CHECK(socket.waitForBytesWritten(1000));
}

template<class Client, class Peer>
static void exchangeWithPeer(Client client, Peer peer) {
    QTcpServer server;
    CHECK(server.listen(QHostAddress::LocalHost, 0));
    auto result = std::async(std::launch::async, client, server.serverPort());
    CHECK(server.waitForNewConnection(2000));
    auto socket = server.nextPendingConnection();
    CHECK(socket);
    peer(*socket);
    socket->close();
    result.get();
}

static void network() {
    CHECK(RedisClient::presence(0, {"x"}).first() == P::Unknown);
    CHECK(RedisClient::presence(65536, {"x"}).first() == P::Unknown);
    CHECK(RedisClient::presence(0, {}).isEmpty());
    const QByteArray get = "*2\r\n$3\r\nGET\r\n$1\r\nx\r\n";
    const QByteArray online = "$6\r\nonline\r\n";
    exchangeWithPeer([](int port) {
        auto result = RedisClient::presence(port, {"a","b","c","d"});
        CHECK(result == QList<P>({P::Online,P::Offline,P::Unknown,P::Online}));
    }, [&](QTcpSocket &s) {
        QByteArray commands;
        for (char c : QByteArray("abcd")) commands += QByteArray(get).replace('x', c);
        expectBytes(s, commands);
        sendBytes(s, "$6\r");
        QThread::msleep(130);
        sendBytes(s, "\non");
        QThread::msleep(10);
        sendBytes(s, "line\r\n$-1\r\n-ERR wrongtype\r\n" + online);
    });
    exchangeWithPeer([](int port) {
        auto result = RedisClient::presence(port, QStringList(129, "x"));
        CHECK(result == QList<P>(129, P::Online));
    }, [&](QTcpSocket &s) {
        expectBytes(s, get.repeated(128));
        sendBytes(s, online.repeated(128));
        expectBytes(s, get);
        sendBytes(s, online);
    });
    for (const QByteArray &bad : QList<QByteArray>{"$6\r\non","$65\r\n","$-2\r\n",
            "$6\r\nonlineXX","$6\nonline\r\n", QByteArray(140,'9')}) {
        exchangeWithPeer([](int port) {
            auto result = RedisClient::presence(port, {"x","x","x"});
            CHECK(result == QList<P>({P::Online,P::Unknown,P::Unknown}));
        }, [&](QTcpSocket &s) {
            expectBytes(s, get.repeated(3));
            sendBytes(s, online + bad);
        });
    }
    exchangeWithPeer([](int port) {
        CHECK(RedisClient::presence(port, {"x"}).first() == P::Unknown);
    }, [&](QTcpSocket &s) {
        expectBytes(s, get);
        CHECK(s.waitForDisconnected(2200));
    });
    // Cross the 64 KiB send chunk and the 16 KiB receive buffer boundaries.
    const QByteArray payload(150000, 'z');
    exchangeWithPeer([&](int port) {
        bool ok = false;
        auto value = RedisClient::command(port, {"ECHO", QString::fromLatin1(payload)}, &ok);
        CHECK(ok && value.toString().toLatin1() == payload);
    }, [&](QTcpSocket &s) {
        const QByteArray body = "$150000\r\n" + payload + "\r\n";
        expectBytes(s, "*2\r\n$4\r\nECHO\r\n" + body);
        sendBytes(s, body);
    });
    for (auto bytes : QList<QByteArray>{"+OK\r\n",":42\r\n","$-1\r\n","-ERR\r\n","+OK"}) {
        exchangeWithPeer([&](int port) {
            bool ok = false;
            auto value = RedisClient::command(port, {"GET","x"}, &ok);
            if (bytes.startsWith(":")) CHECK(ok && value.toInt() == 42);
            else if (bytes.startsWith("$")) CHECK(ok && !value.isValid());
            else if (bytes == "+OK\r\n") CHECK(ok && value.toString() == "OK");
            else CHECK(!ok);
        }, [&](QTcpSocket &s) {
            expectBytes(s, get);
            sendBytes(s, bytes);
        });
    }
    qInfo("PASS TCP fragmentation, pipeline 129/1 connection, errors, timeout and disconnect");
}

static void detection() {
    QSemaphore entered, release;
    std::atomic<int> completed{0};
    for (int i = 0; i < 8; ++i) {
        Detection::pool().start([&] {
            entered.release();
            release.acquire();
            ++completed;
        });
    }
    CHECK(entered.tryAcquire(2, 2000));
    CHECK(!entered.tryAcquire(1, 100));
    release.release(8);
    CHECK(Detection::pool().waitForDone(3000));
    CHECK(completed == 8);

    QJsonObject reply{{"jobId","job-7"},{"synthetic",true},{"detections",QJsonArray{}}};
    QJsonObject config{{"detection_mode","onnx"},{"model_version","v1"}};
    CHECK(Detection::checkReply(reply,"7",{}).isEmpty());
    CHECK(!Detection::checkReply(reply,"8",{}).isEmpty());
    CHECK(!Detection::checkReply(reply,"7",config).isEmpty());
    reply["synthetic"] = false;
    reply["modelVersion"] = "v1";
    CHECK(Detection::checkReply(reply,"7",config).isEmpty());
    CHECK(!Detection::checkReply(reply,"7",{}).isEmpty());
    reply["modelVersion"] = "v2";
    CHECK(!Detection::checkReply(reply,"7",config).isEmpty());
    reply.remove("synthetic");
    CHECK(!Detection::checkReply(reply,"7",config).isEmpty());
    qInfo("PASS detection pool 8/8 mock tasks, two slots, RPC identity and model checks");
}

int main(int argc, char **argv) {
    QCoreApplication app(argc, argv);
    // Optional local integration probes. No production database or credentials required.
    if (argc == 3 && QByteArray(argv[1]) == "--redis") {
        const int port = QByteArray(argv[2]).toInt();
        const auto states = RedisClient::presence(port, QStringList(129, "nv:test:online"));
        CHECK(states == QList<P>(129, P::Online));
        CHECK(RedisClient::presence(port, {"nv:test:absent"}).first() == P::Offline);
        return 0;
    }
    if (argc == 4 && QByteArray(argv[1]) == "--onnx") {
        QFile file(QString::fromLocal8Bit(argv[2]));
        CHECK(file.open(QIODevice::ReadOnly));
        const auto result = QJsonDocument::fromJson(file.readAll()).object();
        QJsonObject model{{"detection_mode","onnx"},{"model_version",QString::fromLatin1(argv[3])}};
        CHECK(Detection::checkReply(result,"7",model).isEmpty());
        CHECK(!result.value("detections").toArray().isEmpty());
        return 0;
    }
    network();
    detection();
}

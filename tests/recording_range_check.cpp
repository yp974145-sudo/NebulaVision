#include "backend/monitor/recordingdownload.h"
#include <QCoreApplication>
#include <QTemporaryDir>
#include <QHttpServer>
#include <QTcpServer>
#include <QNetworkAccessManager>
#include <QNetworkReply>
#include <QEventLoop>
#include <QTimer>

#define CHECK(x) do { if (!(x)) qFatal("Failed at line %d: %s", __LINE__, #x); } while (0)

int main(int argc, char **argv) {
    QCoreApplication app(argc, argv);
    QTemporaryDir dir;
    CHECK(dir.isValid());
    const QString path = dir.filePath("sample.mp4");
    auto get = [&](QByteArray range) { return Monitor::recordingDownload(path, range); };
    CHECK(int(get("").statusCode()) == 410);
    QFile file(path);
    CHECK(file.open(QIODevice::WriteOnly));
    CHECK(int(get("bytes=0-").statusCode()) == 416);
    const QByteArray original("0123456789");
    CHECK(file.write(original) == original.size());
    file.close();
    auto all = get("");
    CHECK(int(all.statusCode()) == 200 && all.data() == original);
    CHECK(all.headers().value("Accept-Ranges") == "bytes");
    auto first = get("bytes=0-3");
    CHECK(int(first.statusCode()) == 206 && first.data() == "0123");
    CHECK(first.headers().value("Content-Range") == "bytes 0-3/10");
    CHECK(first.data() + get("bytes=4-").data() == original);
    CHECK(get("bytes=9-99").data() == "9");
    CHECK(get("BYTES=-3").data() == "789");
    CHECK(get("bytes=-99").data() == original);
    CHECK(get("items=2-4").data() == original);
    for (const auto *range : {"bytes=-0","bytes=10-","bytes=7-1","bytes=1-2,4-5",
                               "bytes=+1-2","bytes=3--4","bytes=9999999999999999999999-"}) {
        auto bad = get(range);
        CHECK(int(bad.statusCode()) == 416 && bad.data().isEmpty());
        CHECK(bad.headers().value("Content-Range") == "bytes */10");
    }
    QHttpServer server;
    QTcpServer listener; // bind reparents it, so destroy the listener first
    CHECK(listener.listen(QHostAddress::LocalHost, 0));
    CHECK(server.route("/sample", [&](const QHttpServerRequest &request) {
        return get(request.headers().combinedValue("Range"));
    }));
    CHECK(server.bind(&listener));
    QNetworkAccessManager manager;
    auto overHttp = [&](QByteArray range, int status, QByteArray expected) {
        QNetworkRequest req(QUrl(QString("http://127.0.0.1:%1/sample").arg(listener.serverPort())));
        if (!range.isEmpty()) req.setRawHeader("Range", range);
        QEventLoop loop;
        auto *reply = manager.get(req);
        QObject::connect(reply, &QNetworkReply::finished, &loop, &QEventLoop::quit);
        QTimer::singleShot(3000, reply, &QNetworkReply::abort);
        loop.exec();
        CHECK(reply->attribute(QNetworkRequest::HttpStatusCodeAttribute).toInt() == status);
        CHECK(reply->rawHeader("Content-Range") == expected);
        const auto bytes = reply->readAll();
        reply->deleteLater();
        return bytes;
    };
    auto prefix = overHttp("bytes=0-3", 206, "bytes 0-3/10");
    auto rest = overHttp("bytes=4-", 206, "bytes 4-9/10");
    CHECK(prefix + rest == overHttp("", 200, {}));
    CHECK(prefix + rest == original);
    CHECK(overHttp("bytes=10-", 416, "bytes */10").isEmpty());
    CHECK(file.resize(64 * 1024 * 1024 + 1));
    CHECK(int(get("bytes=0-1").statusCode()) == 413);
}

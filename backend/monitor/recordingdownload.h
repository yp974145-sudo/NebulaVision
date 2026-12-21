#pragma once
#include <QFile>
#include <QHttpServerResponse>
#include <QMimeDatabase>
#include <algorithm>
#include <optional>

namespace Monitor {
struct ByteSpan {
    qint64 first;
    qint64 length;
};

// One inclusive byte range. The caller handles full responses and unknown units.
inline std::optional<ByteSpan> singleRange(QByteArray spec, qint64 size) {
    if (size <= 0 || spec.size() > 80 || spec.count('-') != 1) return {};
    const auto dash = spec.indexOf('-');
    auto number = [](const QByteArray &digits) -> qint64 {
        if (digits.isEmpty()) return -1;
        for (char c : digits)
            if (c < '0' || c > '9') return -1;
        bool ok = false;
        const auto value = digits.toLongLong(&ok);
        return ok ? value : -1;
    };
    if (dash == 0) {
        const qint64 suffix = number(spec.mid(1));
        if (suffix <= 0) return {};
        const auto length = std::min(size, suffix);
        return ByteSpan{size - length, length};
    }
    const auto first = number(spec.left(dash));
    if (first < 0 || first >= size) return {};
    const auto last = dash + 1 == spec.size() ? size - 1 : number(spec.mid(dash + 1));
    if (last < first) return {};
    return ByteSpan{first, std::min(last, size - 1) - first + 1};
}

// Call only after Service::file has checked the user, recording state and storage key.
inline QHttpServerResponse recordingDownload(const QString &path, QByteArray range) {
    using Status = QHttpServerResponder::StatusCode;
    QFile file(path);
    if (!file.open(QIODevice::ReadOnly)) return QHttpServerResponse(Status(410));
    const qint64 size = file.size();
    if (size < 0) return QHttpServerResponse(Status(500));
    if (size > 64 * 1024 * 1024) return QHttpServerResponse(Status(413));
    range = range.trimmed();
    const bool partial = range.left(6).toLower() == "bytes=";
    const auto span = partial ? singleRange(range.mid(6), size)
                              : std::optional<ByteSpan>(ByteSpan{0, size});
    const auto total = QByteArray::number(size);
    if (!span) {
        QHttpServerResponse response(Status(416));
        auto headers = response.headers();
        headers.append("Content-Range", "bytes */" + total);
        headers.append("Accept-Ranges", "bytes");
        response.setHeaders(headers);
        return response;
    }
    if (!file.seek(span->first)) return QHttpServerResponse(Status(500));
    auto data = file.read(span->length);
    if (data.size() != span->length) return QHttpServerResponse(Status(500));
    auto mime = QMimeDatabase().mimeTypeForFile(path, QMimeDatabase::MatchExtension).name().toUtf8();
    QHttpServerResponse response(mime, std::move(data), Status(partial ? 206 : 200));
    auto headers = response.headers();
    headers.append("Accept-Ranges", "bytes");
    headers.append("Cache-Control", "private, no-store");
    if (partial) {
        const auto first = QByteArray::number(span->first);
        const auto last = QByteArray::number(span->first + span->length - 1);
        headers.append("Content-Range", "bytes " + first + "-" + last + "/" + total);
    }
    response.setHeaders(headers);
    return response;
}
} // namespace Monitor

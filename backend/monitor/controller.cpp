#include "controller.h"
#include "recordingdownload.h"
#include "../apiserver.h"
namespace Monitor {
// 保留原来两个列表对空 size 参数的不同处理。
static Result list(Service &service, const QUrlQuery &query, bool events) {
    Page page;
    bool valid = true;
    const auto pageText = query.queryItemValue("page");
    const auto sizeText = query.queryItemValue("size");
    if (!pageText.isEmpty()) page.page = pageText.toInt(&valid);
    if (!valid || page.page < 1 || page.page > 1000000) return fail("invalid page", 400);
    if (!sizeText.isEmpty() || (events && query.hasQueryItem("size"))) page.size = sizeText.toInt(&valid);
    if (!valid || page.size < 1 || page.size > 100) return fail("invalid size", 400);
    const auto day = query.queryItemValue("date");
    if (!day.isEmpty()) {
        page.date = QDate::fromString(day, Qt::ISODate);
        if (!page.date.isValid() || page.date.toString(Qt::ISODate) != day) return fail("invalid date", 400);
    }
    return events ? service.events(page) : service.recordings(page);
}

static Result dispatch(const ApiRequest &r, Service &service, const QString &key) {
    const auto &path = r.path;
    const bool post = r.method == QHttpServerRequest::Method::Post;
    const bool get = r.method == QHttpServerRequest::Method::Get;
    if (path == "/api/cameras/register") return post ? service.registerDevice(r.body) : fail("method", 405);
    if (path == "/api/cameras/heartbeat") return post ? service.heartbeat(r.body) : fail("method", 405);
    if (path == "/api/events/gesture") return post ? service.gesture(r.body) : fail("method", 405);
    if (path == "/api/events/clip") return post ? service.clip(r.body) : fail("method", 405);
    if (path == "/api/recordings/capture") return post ? service.capture(r.body, key) : fail("method", 405);
    if (!get) return fail(path.startsWith("/api/recordings") ? "method" : "method not allowed", 405);
    if (path == "/api/cameras") return service.cameras();
    if (path == "/api/events" || path == "/api/recordings")
        return list(service, r.query, path == "/api/events");
    const qint64 id = r.query.queryItemValue("id").toLongLong();
    if (path == "/api/recordings/file") return id > 0 ? service.file(id) : fail("invalid recording", 400);
    if (path == "/api/camera" || path == "/api/cameras/source")
        return id > 0 ? service.camera(id, path == "/api/cameras/source") : fail("invalid camera", 400);
    return fail("not found", 404);
}

QHttpServerResponse handle(const ApiRequest &request, Service &service, const QString &sessionKey) {
    const Result result = dispatch(request, service, sessionKey);
    if (!result.file.isEmpty()) return recordingDownload(result.file, request.recordingRange);
    return QHttpServerResponse(result.data, static_cast<QHttpServerResponder::StatusCode>(result.status));
}
} // namespace Monitor

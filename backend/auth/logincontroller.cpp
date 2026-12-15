#include "logincontroller.h"
#include "loginservice.h"
#include "userrepository.h"

namespace {
QHttpServerResponse errorResponse(int code, const QString &message)
{
    return QHttpServerResponse(QJsonObject{{"error", message}}, static_cast<QHttpServerResponder::StatusCode>(code));
}
}

QHttpServerResponse LoginController::handle(QHttpServerRequest::Method method, const QJsonObject &body,
                                            const QSqlDatabase &db, LoginService &service)
{
    if (method != QHttpServerRequest::Method::Post) return errorResponse(405, "method not allowed");
    const QString username = body.value("username").toString();
    const QString password = body.value("password").toString();
    if (username.isEmpty() || username.size() > 64 || password.size() > 256)
        return errorResponse(400, "invalid login");

    const UserRepository users(db);
    const auto result = service.login(users, username, password);
    switch (result.status) {
    case LoginResult::RateLimited: return errorResponse(429, "login rate exceeded");
    case LoginResult::InvalidCredentials: return errorResponse(401, "invalid credentials");
    case LoginResult::CapacityReached: return errorResponse(503, "session capacity reached");
    case LoginResult::Unavailable: return errorResponse(503, "login unavailable");
    case LoginResult::Success:
        return QHttpServerResponse(QJsonObject{{"token", result.token}, {"userId", QString::number(result.userId)},
                                               {"username", username}, {"expiresIn", result.expiresIn}});
    }
    return errorResponse(503, "login unavailable");
}

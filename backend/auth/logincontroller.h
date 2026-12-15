#pragma once
#include <QHttpServerRequest>
#include <QHttpServerResponse>
#include <QJsonObject>

class LoginService;
class QSqlDatabase;

class LoginController {
public:
    static QHttpServerResponse handle(QHttpServerRequest::Method method, const QJsonObject &body,
                                      const QSqlDatabase &db, LoginService &service);
};

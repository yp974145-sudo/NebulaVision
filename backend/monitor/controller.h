#pragma once
#include "monitor.h"
#include <QHttpServerResponse>
struct ApiRequest;
namespace Monitor {
QHttpServerResponse handle(const ApiRequest &request, Service &service, const QString &sessionKey);
}

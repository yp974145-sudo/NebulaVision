#pragma once
#include <QSqlDatabase>
#include <QString>

struct LoginUser {
    qint64 id = 0;
    QString passwordHash;
    bool active = false;
};

// 只在一次请求的工作线程中使用，不跨线程保存数据库连接。
class UserRepository {
public:
    explicit UserRepository(const QSqlDatabase &database) : db(database) {}
    bool findForLogin(const QString &username, LoginUser &user) const;
    void recordLogin(qint64 userId) const;
private:
    QSqlDatabase db;
};

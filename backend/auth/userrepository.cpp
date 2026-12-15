#include "userrepository.h"
#include <QSqlQuery>
#include <QVariant>

bool UserRepository::findForLogin(const QString &username, LoginUser &user) const
{
    user = {};
    QSqlQuery query(db);
    query.prepare("SELECT id,password_hash,status FROM users WHERE username=?");
    query.addBindValue(username);
    if (!query.exec()) return false;
    // 查询成功但没有匹配用户时，交给服务层统一处理无效凭据。
    if (query.next()) {
        user.id = query.value(0).toLongLong();
        user.passwordHash = query.value(1).toString();
        user.active = query.value(2).toString() == "active";
    }
    return true;
}

void UserRepository::recordLogin(qint64 userId) const
{
    QSqlQuery query(db);
    query.prepare("UPDATE users SET last_login_at=UTC_TIMESTAMP() WHERE id=?");
    query.addBindValue(userId);
    if (!query.exec()) qWarning("last_login_at update failed");
}

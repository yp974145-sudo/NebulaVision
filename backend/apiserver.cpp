#include "apiserver.h"
#include "auth/logincontroller.h"
#include "mediaadapter.h"
#include "serverdb.h"
#include "monitor/controller.h"
#include "redisclient.h"
#include "detectionjobs.h"
#include <QRegularExpression>
#include <QDir>
#include <QtConcurrent>
#include <QJsonDocument>
#include <QJsonArray>
#include <QSqlQuery>
#include <QSqlError>
#include <QDateTime>
#include <QTimeZone>
#include <QUuid>
#include <QHostAddress>
#include <QFileInfo>
#include <QPasswordDigestor>
#include <QRandomGenerator>
#include <QMutexLocker>
#include <QHttpServerConfiguration>

using Status=QHttpServerResponder::StatusCode;
static QHttpServerResponse reply(const QJsonObject &data,int code=200) {
    return QHttpServerResponse(data,static_cast<Status>(code));
}
static QHttpServerResponse fail(const QString &message,int code) {
    return reply(QJsonObject{{"error",message}},code);
}
// 每个工作请求拥有自己的连接；query必须在这个对象之前销毁。
ApiServer::ApiServer(const QJsonObject &config):
    loginService(config.value("token_ttl_seconds").toInt(3600)), config(config) {
    QHttpServerConfiguration limits;limits.setMaximumBodySize(17*1024*1024);http.setConfiguration(limits);
    http.route("/health",[](){return reply(QJsonObject{{"status","ok"},{"service","NebulaVision C++ API"}});});
    QStringList paths={"/api/events","/api/cameras","/api/camera","/api/login","/api/logout","/api/me","/api/media/play","/api/media/publish","/internal/media/auth","/api/recordings","/api/recordings/capture","/api/recordings/file","/api/status","/api/cameras/heartbeat","/api/detections/start","/api/detections/job"};
    paths.append("/api/users");
    paths.append("/api/cameras/register");paths.append("/api/cameras/source");paths.append("/api/events/gesture");
    paths.append("/api/events/clip");
    for(const QString &path:paths) {
        http.route(path,[this](const QHttpServerRequest &request){
            ApiRequest snapshot;
            snapshot.path=request.url().path();snapshot.method=request.method();
            snapshot.query=request.query();snapshot.body=QJsonDocument::fromJson(request.body()).object();
            // No strong validator yet. If-Range must fall back to the complete representation.
            if (snapshot.path == "/api/recordings/file" && request.value("If-Range").isEmpty())
                snapshot.recordingRange = request.headers().combinedValue("Range");
            snapshot.token=QString::fromUtf8(request.value("Authorization"));
            // 工作线程执行数据库操作，HTTP事件循环不等待同步SQL。
            return QtConcurrent::run([this,snapshot](){return handle(snapshot);});
        });
    }
}
bool ApiServer::listen() {
    int port=config.value("port").toInt(18880);
    if(port<1024 || port>65535)return false;
    if(!tcp.listen(QHostAddress::LocalHost,quint16(port)))return false;
    return http.bind(&tcp);
}
QHttpServerResponse ApiServer::handle(const ApiRequest &request) {
    ServerDb connection(config);
    if(!connection.db.isOpen())return fail("database unavailable",503);
    if(request.path=="/api/login")
        return LoginController::handle(request.method,request.body,connection.db,loginService);
    QSqlQuery auth(connection.db);
    if(request.path=="/internal/media/auth") {
        if(request.method!=QHttpServerRequest::Method::Post)return fail("method",405);
        QString token=request.body.value("token").toString();
        if(token.isEmpty()) token=QUrlQuery(request.body.value("query").toString()).queryItemValue("token");
        QJsonObject claims=MediaAdapter::verify(token,config.value("media_secret").toString());
        if(claims.isEmpty())return fail("media authentication required",401);
        if(claims.value("action")!=request.body.value("action") || claims.value("path")!=request.body.value("path"))return fail("media scope forbidden",403);
        const auto ownerSession=loginService.session(claims.value("session").toString());
        if(!ownerSession.userId || ownerSession.expires<QDateTime::currentDateTimeUtc())
            return fail("media session expired",401);
        const qint64 owner=ownerSession.userId;
        auth.prepare("SELECT status FROM users WHERE id=?");auth.addBindValue(owner);
        if(!auth.exec() || !auth.next() || auth.value(0).toString()!="active")return fail("media account disabled",403);
        auth.prepare("SELECT 1 FROM user_roles ur JOIN roles r ON r.id=ur.role_id WHERE ur.user_id=? AND r.code='admin'");auth.addBindValue(owner);
        bool ownerAdmin=auth.exec() && auth.next();
        if(claims.value("action").toString()=="publish" && !ownerAdmin)return fail("publish forbidden",403);
        if(!ownerAdmin) {
            auth.prepare("SELECT 1 FROM user_camera_permissions WHERE user_id=? AND camera_id=?");auth.addBindValue(owner);auth.addBindValue(claims.value("cameraId").toString());
            if(!auth.exec() || !auth.next())return fail("media camera forbidden",403);
        }
        return reply(QJsonObject{{"expireAt",QDateTime::fromSecsSinceEpoch(qint64(claims.value("expires").toDouble()),QTimeZone::UTC).toString(Qt::ISODate)}});
    }

    if(!request.token.startsWith("Bearer "))return fail("authentication required",401);
    const QString key=LoginService::sessionKey(request.token.mid(7));
    const bool logout=request.path=="/api/logout";
    const bool post=request.method==QHttpServerRequest::Method::Post;
    const auto current=loginService.session(key,logout && post);
    if(!current.userId)return fail("invalid session",401);
    if(current.expires<QDateTime::currentDateTimeUtc())return fail("expired session",401);
    const qint64 userId=current.userId;
    if(logout){
        if(!post)return fail("method not allowed",405);
        return reply(QJsonObject{{"loggedOut",true}});
    }
    auth.prepare("SELECT status FROM users WHERE id=?");auth.addBindValue(userId);
    if(!auth.exec() || !auth.next() || auth.value(0).toString()!="active")return fail("account disabled",401);
    auth.prepare("SELECT 1 FROM user_roles ur JOIN roles r ON r.id=ur.role_id WHERE ur.user_id=? AND r.code='admin'");auth.addBindValue(userId);
    bool admin=auth.exec() && auth.next();

    int redisPort=config.value("redis_port").toInt(16379);
    int limit=config.value("rate_per_minute").toInt(120);
    bool redisOk=false;
    QString rateKey=QString("nv:rate:%1:%2").arg(userId).arg(QDateTime::currentSecsSinceEpoch()/60);
    QVariant rate=RedisClient::command(redisPort,QStringList()<<"EVAL"<<"local n=redis.call('INCR',KEYS[1]); if n==1 then redis.call('EXPIRE',KEYS[1],ARGV[1]); end; return n"<<"1"<<rateKey<<"60",&redisOk);
    if(redisOk){if(rate.toLongLong()>limit)return fail("rate limit exceeded",429);}
    else {
        // Redis故障时仍有进程内保护，但不宣称跨进程共享限流。
        QMutexLocker lock(&limitMutex);auto &counter=fallbackLimits[userId];qint64 minute=QDateTime::currentSecsSinceEpoch()/60;
        if(counter.second!=minute){counter={0,minute};}if(++counter.first>limit)return fail("local rate limit exceeded",429);
    }

    if(request.path=="/api/camera" || request.path.startsWith("/api/cameras")
       || request.path.startsWith("/api/events") || request.path.startsWith("/api/recordings")){
        Monitor::Service service(connection.db,{userId,admin},config);
        return Monitor::handle(request,service,key);
    }
    if(request.path=="/api/users") {
        if(!admin)return fail("admin required",403);
        if(request.method!=QHttpServerRequest::Method::Post)return fail("method",405);
        QString name=request.body.value("username").toString().trimmed();
        QString password=request.body.value("password").toString();
        QJsonArray cameras=request.body.value("cameraIds").toArray();
        if(!QRegularExpression("^[A-Za-z0-9_]{3,32}$").match(name).hasMatch() || password.size()<6 || password.size()>128 || cameras.size()>100)
            return fail("invalid account",400);
        if(request.body.contains("role") && request.body.value("role").toString()!="viewer")return fail("viewer role only",400);
        for(const QJsonValue &camera:cameras){
            bool ok=false;qint64 id=camera.toString().toLongLong(&ok);if(!ok || id<=0)return fail("invalid camera",400);
            auth.prepare("SELECT 1 FROM cameras WHERE id=?");auth.addBindValue(id);
            if(!auth.exec())return fail("database error",500);
            if(!auth.next())return fail("camera missing",404);
        }
        auth.finish();
        QByteArray salt(16,0);for(int i=0;i<salt.size();i++)salt[i]=char(QRandomGenerator::system()->generate()&255);
        QByteArray hash=QPasswordDigestor::deriveKeyPbkdf2(QCryptographicHash::Sha256,password.toUtf8(),salt,200000,32);
        QString stored="pbkdf2_sha256$200000$"+QString::fromLatin1(salt.toBase64())+"$"+QString::fromLatin1(hash.toBase64());
        if(!connection.db.transaction())return fail("transaction unavailable",500);
        auto abort=[&](int code){auth.finish();connection.db.rollback();return fail("account creation failed",code);};
        auth.prepare("INSERT INTO users(username,password_hash,status) VALUES (?,?,'active')");auth.addBindValue(name);auth.addBindValue(stored);
        if(!auth.exec())return abort(auth.lastError().nativeErrorCode()=="1062"?409:500);
        QString id=auth.lastInsertId().toString();
        auth.prepare("INSERT INTO user_roles(user_id,role_id) SELECT ?,id FROM roles WHERE code='viewer'");auth.addBindValue(id);
        if(!auth.exec() || auth.numRowsAffected()!=1)return abort(500);
        for(const QJsonValue &camera:cameras){
            auth.prepare("INSERT IGNORE INTO user_camera_permissions(user_id,camera_id) VALUES (?,?)");auth.addBindValue(id);auth.addBindValue(camera.toString());
            if(!auth.exec())return abort(500);
        }
        auth.finish();if(!connection.db.commit())return abort(500);
        return reply(QJsonObject{{"id",id},{"username",name},{"role","viewer"}},201);
    }
    if(request.path=="/api/status")return reply(QJsonObject{{"redis",redisOk?"available":"unavailable"},{"rateMode",redisOk?"redis":"local-fallback"}});
    if(request.path=="/api/me")return reply(QJsonObject{{"id",QString::number(userId)},{"admin",admin}});

    if(request.path=="/api/media/play" || request.path=="/api/media/publish") {
        if(request.method!=QHttpServerRequest::Method::Post)return fail("method",405);
        bool publishing=request.path.endsWith("publish");
        if(publishing && !admin)return fail("publish forbidden",403);
        bool valid=false;qint64 camera=request.body.value("cameraId").toString().toLongLong(&valid);
        if(!valid || camera<=0)return fail("invalid camera",400);
        auth.prepare("SELECT camera_key,enabled FROM cameras WHERE id=?");auth.addBindValue(camera);
        if(!auth.exec() || !auth.next())return fail("camera missing",404);
        QString path=auth.value(0).toString();
        if(!auth.value(1).toBool())return fail("camera disabled",409);
        if(!admin) {
            auth.prepare("SELECT 1 FROM user_camera_permissions WHERE user_id=? AND camera_id=?");auth.addBindValue(userId);auth.addBindValue(camera);
            if(!auth.exec() || !auth.next())return fail("camera forbidden",403);
        }
        QDateTime expires=QDateTime::currentDateTimeUtc().addSecs(3600);
        expires=qMin(expires,current.expires);
        QJsonObject claims{{"session",key},{"cameraId",QString::number(camera)},{"path",path},
            {"action",publishing?"publish":"read"},{"expires",double(expires.toSecsSinceEpoch())}};
        QString token=MediaAdapter::sign(claims,config.value("media_secret").toString());
        QString url="rtsp://127.0.0.1:18554/"+path+"?token="+token;
        return reply(QJsonObject{{"url",url},{"expiresAt",expires.toString(Qt::ISODate)}});
    }

    if(request.path=="/api/detections/start") {
        if(request.method!=QHttpServerRequest::Method::Post)return fail("method",405);
        if(!admin)return fail("detection admin required",403);
        QString jobKey=request.body.value("jobKey").toString();
        if(!QRegularExpression("^[A-Za-z0-9_-]{8,64}$").match(jobKey).hasMatch())return fail("invalid job key",400);
        bool valid=false;qint64 recording=request.body.value("recordingId").toString().toLongLong(&valid);
        if(request.body.contains("threshold") && !request.body.value("threshold").isDouble())return fail("threshold must be numeric",400);
        if(request.body.contains("roi") && !request.body.value("roi").isArray())return fail("region must be array",400);
        double threshold=request.body.value("threshold").toDouble(.25);QJsonArray roi=request.body.value("roi").toArray();
        for(const QJsonValue &coordinate:roi)if(!coordinate.isDouble() || !qIsFinite(coordinate.toDouble()))return fail("invalid region coordinate",400);
        if(!valid || recording<=0 || !qIsFinite(threshold) || threshold<.05 || threshold>.95)return fail("invalid detection parameters",400);
        if(!roi.isEmpty() && (roi.size()!=4 || !(0<=roi[0].toDouble() && roi[0].toDouble()<roi[2].toDouble() && roi[2].toDouble()<=1 && 0<=roi[1].toDouble() && roi[1].toDouble()<roi[3].toDouble() && roi[3].toDouble()<=1)))return fail("invalid region",400);
        auth.prepare("SELECT camera_id,object_key,status FROM recordings WHERE id=?");auth.addBindValue(recording);
        if(!auth.exec() || !auth.next())return fail("recording missing",404);
        QString camera=auth.value(0).toString();QString filename=auth.value(1).toString();if(auth.value(2).toString()!="ready")return fail("recording not ready",409);
        if(QFileInfo(filename).fileName()!=filename)return fail("invalid storage key",500);
        QString path=QDir(config.value("recording_root").toString()).filePath(filename);if(!QFileInfo(path).isFile())return fail("recording file missing",410);
        QByteArray input=QJsonDocument(QJsonObject{{"recordingId",QString::number(recording)},{"threshold",threshold},{"roi",roi},{"mode",config.value("detection_mode")},{"modelVersion",config.value("model_version")}}).toJson(QJsonDocument::Compact);
        QString fingerprint=QString::fromLatin1(QCryptographicHash::hash(input,QCryptographicHash::Sha256).toHex());
        // One listener process. Concurrent retries must see the first insert
        // before checking capacity. Inference still runs outside this lock.
        static QMutex admission;
        QMutexLocker guard(&admission);
        auth.prepare("SELECT id,input_hash,owner_id,status FROM detection_jobs WHERE job_key=?");auth.addBindValue(jobKey);
        if(!auth.exec())return fail("job lookup failed",500);
        if(auth.next()){
            if(auth.value(1).toString()!=fingerprint || auth.value(2).toLongLong()!=userId)return fail("idempotency key reused with different payload",409);
            return reply(QJsonObject{{"id",auth.value(0).toString()},{"status",auth.value(3).toString()},{"reused",true}});
        }
        if (!auth.exec("SELECT COUNT(*) FROM detection_jobs WHERE status IN ('queued','running')") || !auth.next())
            return fail("detection queue unavailable", 503);
        if (auth.value(0).toInt() >= 8) return fail("detection queue full", 429);
        auth.prepare("INSERT INTO detection_jobs(job_key,owner_id,camera_id,recording_id,input_hash,status) VALUES (?,?,?,?,?,'queued')");auth.addBindValue(jobKey);auth.addBindValue(userId);auth.addBindValue(camera);auth.addBindValue(recording);auth.addBindValue(fingerprint);
        if(!auth.exec())return fail("job collision, retry same key",409);
        QString id=auth.lastInsertId().toString();DetectionJobs::start(config,id,QString::number(recording),path,float(threshold),roi);
        return reply(QJsonObject{{"id",id},{"status","queued"}},202);
    }
    if(request.path=="/api/detections/job") {
        bool valid=false;qint64 id=request.query.queryItemValue("id").toLongLong(&valid);if(!valid || id<=0)return fail("invalid job",400);
        auth.prepare("SELECT owner_id,status,result_json,error_code FROM detection_jobs WHERE id=?");auth.addBindValue(id);
        if(!auth.exec() || !auth.next())return fail("job missing",404);
        if(!admin && auth.value(0).toLongLong()!=userId)return fail("job forbidden",403);
        return reply(QJsonObject{{"id",QString::number(id)},{"status",auth.value(1).toString()},{"result",QJsonDocument::fromJson(auth.value(2).toByteArray()).object()},{"error",auth.value(3).toString()}});
    }
    return fail("not found",404);
}

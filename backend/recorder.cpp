#include "recorder.h"
#include "recordingfailure.h"
#include <QDebug>
#include "serverdb.h"
#include <QtConcurrent>
#include <QSemaphore>
#include <QProcess>
#include <QDir>
#include <QFileInfo>
#include <QFile>
#include <QStorageInfo>
static QSemaphore recordingSlots(2);
void Recorder::start(const QJsonObject &config,const QString &id,const QString &filename,const QString &url,int seconds) {
    // 请求立即返回202，录制在独立工作任务执行。最多同时两段。
    (void)QtConcurrent::run([config,id,filename,url,seconds]() {
        bool slot=recordingSlots.tryAcquire();
        bool ready=false;
        QString root=config.value("recording_root").toString();
        QString partial=QDir(root).filePath(filename+".part.mp4");
        QString finalPath=QDir(root).filePath(filename);
        QString stage="prepare", reason="slots_busy";
        if(slot && (root.isEmpty() || !QDir().mkpath(root))) {
            reason="directory_unavailable";
        } else if(slot) {
            QStorageInfo storage(root);storage.refresh();
            reason=storage.isValid() ? "low_disk_space" : "storage_unavailable";
            if(storage.bytesAvailable()>32*1024*1024) {
                QProcess process;

                stage="capture";
                QString ffmpeg=config.value("ffmpeg").toString();
                process.start(ffmpeg,QStringList()<<"-hide_banner"<<"-loglevel"<<"error"<<"-nostdin"<<"-y"<<"-rtsp_transport"<<"tcp"<<"-timeout"<<"3000000"<<"-i"<<url<<"-t"<<QString::number(seconds)<<"-an"<<"-vf"<<"setpts=PTS-STARTPTS"<<"-c:v"<<"libx264"<<"-preset"<<"veryfast"<<"-pix_fmt"<<"yuv420p"<<"-g"<<"30"<<"-movflags"<<"+faststart"<<partial);
                if(!process.waitForStarted(3000)) {
                    reason="ffmpeg_start_failed";
                } else if(!process.waitForFinished((seconds+10)*1000)) {
                    process.kill();process.waitForFinished(2000);
                    reason="capture_timeout";
                } else if(process.exitStatus()!=QProcess::NormalExit || process.exitCode()!=0) {
                    reason=recordingFailure(process.readAllStandardError());
                } else if(QFileInfo(partial).size()<=0) {
                    reason="empty_output";
                } else {
                    stage="verify";
                    // 实际解码一帧。部分坏文件会返回退出码 0，但没有产生视频帧。
                    process.start(ffmpeg,{"-hide_banner","-loglevel","error","-nostdin","-i",partial,
                                          "-map","0:v:0","-frames:v","1","-vf","scale=1:1",
                                          "-pix_fmt","rgb24","-f","rawvideo","pipe:1"});
                    if(!process.waitForStarted(3000)) {
                        reason="ffmpeg_start_failed";
                    } else if(!process.waitForFinished(5000)) {
                        process.kill();process.waitForFinished(1000);
                        reason="verify_timeout";
                    } else if(process.exitStatus()!=QProcess::NormalExit || process.exitCode()!=0) {
                        reason=recordingFailure(process.readAllStandardError());
                    } else if(process.readAllStandardOutput().size()!=3) {
                        reason="no_video_frame";
                    } else {
                        stage="publish";
                        ready=QFile::rename(partial,finalPath);
                        reason="rename_failed";
                    }
                }
            }
        }
        if(!ready)qWarning().noquote()<<"recording_failed id="<<id<<"stage="<<stage<<"reason="<<reason;
        if(!ready && QFileInfo(partial).isFile())QFile::remove(partial); // 只清理本任务尚未发布的临时片。
        ServerDb connection(config);QSqlQuery query(connection.db);
        query.prepare("UPDATE recordings SET status=?,ended_at=UTC_TIMESTAMP(3),bytes=? WHERE id=? AND status='writing'");
        query.addBindValue(ready?"ready":"failed");query.addBindValue(ready?QFileInfo(finalPath).size():0);query.addBindValue(id);
        if(!query.exec() || query.numRowsAffected()!=1)
            qWarning().noquote()<<"recording_status_update_failed id="<<id<<"file_published="<<ready;
        // DB更新失败时保留文件供对账，不谎报ready，也不删除其他录像。
        if(slot)recordingSlots.release();
    });
}

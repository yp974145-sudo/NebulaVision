#ifndef ALERTCLIPRECORDER_H
#define ALERTCLIPRECORDER_H
#include <QObject>
#include <QJsonObject>
#include <QImage>
#include <QList>
// 5帧/秒，保留最多3秒历史；报警后再收集5秒，同一时间采集一段，已封片的失败任务独立保存在磁盘。
class AlertClipRecorder:public QObject {
    Q_OBJECT
public:
    explicit AlertClipRecorder(QObject *parent=nullptr):QObject(parent){}
    void sample(const QImage &frame);
    static bool remember(const QJsonObject &event);
    static void acknowledge(const QString &key);
    void begin(const QString &eventKey);
    void finish();
    void retry();
    void restore(const QString &cameraId);
    void resetHistory(){history.clear();}
signals:
    void statusChanged(const QString &text);
private:
    bool selectPending();
    bool saveMetadata();
    void upload();
    QString lastAttempt;
    bool eventOnly=false;
    QList<QImage> history,frames;
    QString key,token,path,cameraId;
    int before=0,after=0,expectedFrames=0;
    bool collecting=false,busy=false;
};
#endif

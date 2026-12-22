#include "../player/ffmpegplayer.h"
#include <QApplication>
#include <QFile>
#include <cstdio>

// Act as a deterministic raw RGB producer when launched by DecodeTask.
int main(int argc, char **argv) {
    if (argc > 1 && QByteArray(argv[1]) == "-hide_banner") {
        QFile pipe;
        if (!pipe.open(stdout, QIODevice::WriteOnly)) return 2;
        bool partial = false;
        for (int i=1; i<argc; ++i) partial |= QByteArray(argv[i]).contains("partial");
        if (partial) {
            for (int i=0; i<110; ++i) {
                pipe.write("x", 1);
                pipe.flush();
                QThread::msleep(100);
            }
        } else {
            pipe.write(QByteArray(640*360*3, 'x'));
            pipe.flush();
            QThread::msleep(200);
        }
        return 0;
    }
    QApplication app(argc, argv);
    qputenv("NEBULAVISION_FFMPEG", app.applicationFilePath().toUtf8());
    QWidget parent;
    FfmpegPlayer player(&parent);
    int attempts=0, frames=0;
    bool timeout=false;
    QObject::connect(&player,&FfmpegPlayer::frameDisplayed,[&]{ ++frames; });
    QObject::connect(&player,&VideoPlayer::playbackError,[&](QString msg){
        timeout = msg.contains("5");
    });
    QObject::connect(&player,&FfmpegPlayer::retryScheduled,[&](int delay){
        ++attempts;
        if (attempts==1 && delay==1000 && frames==1) {
            player.pause();
            QTimer::singleShot(1400,&app,[&]{
                if (frames!=1 || attempts!=1) app.exit(3);
                else player.resume();
            });
        } else if (attempts==2 && delay==1000 && frames==2) {
            // Explicit resume opens a fresh session.
        } else if (attempts==3 && delay==2000 && frames==3) {
            player.open("rtsp://partial/live");
        } else if (attempts==4 && delay==1000 && frames==3 && timeout) {
            player.stop();
            QTimer::singleShot(1300,&app,[&]{ app.exit(attempts==4 && frames==3 ? 0 : 4); });
        } else app.exit(5);
    });
    player.open("rtsp://flap/live");
    return app.exec();
}

#include <QApplication>
#include <QDir>
#include "util/winmanager.h"
#include "util/dbconn.h"
#include "util/devdbconnection.h"
#include "util/logredaction.h"

#ifdef NEBULA_LOCAL_DEBUG
#include <QMessageBox>
#include <QProcess>
#include <QProcessEnvironment>

// Qt Creator 只启动当前目标。让本机客户端异步等待后台，避免重复打开客户端。
static void prepareLocalServices(QWidget &window)
{
    if (!qEnvironmentVariableIsEmpty("NEBULAVISION_API_URL"))
        return; // 完整演示已准备好服务，或开发者指定了自己的服务器。

    QDir bin(QCoreApplication::applicationDirPath());
    QString python = qEnvironmentVariable("NEBULAVISION_AGENT_PYTHON");
    if (python.isEmpty()) python = QDir::homePath() + "/.cache/codex-runtimes/codex-primary-runtime/dependencies/python/python.exe";
    QString launcher = bin.absoluteFilePath("../scripts/demo_launcher.py");
    QString resources = qEnvironmentVariable("NEBULAVISION_RESOURCES_ROOT");
    if (resources.isEmpty()) resources = bin.absoluteFilePath("../../x");
    resources = QDir::cleanPath(resources);
    if (!QDir(resources).mkpath("runtime-state")) {
        QMessageBox::warning(&window, "后台未就绪", "无法创建后台状态目录，请检查资源路径和写入权限。");
        return;
    }
    auto *process = new QProcess(&window);
    auto env = QProcessEnvironment::systemEnvironment();
    // GDB 可能设置自己的 Python 目录，不能让它覆盖演示运行环境。
    env.remove("PYTHONHOME");
    env.remove("PYTHONPATH");
    env.insert("NEBULAVISION_CMAKE_DEBUG", "1");
    process->setWorkingDirectory(QDir::cleanPath(resources));
    process->setStandardErrorFile(resources + "/runtime-state/launcher.log", QIODevice::Append);
    process->setProcessEnvironment(env);
    const QString title = window.windowTitle();
    window.setWindowTitle(title + "（正在检查本机后台，请稍候）");
    auto complete = [&window, title, process](bool ok) {
        process->deleteLater();
        window.setWindowTitle(title);
        if (!ok && window.isVisible())
            QMessageBox::warning(&window, "后台未就绪",
                "请检查 MySQL 和调试版后台。若旧演示仍在运行，请先用 x 目录中的停止后端.cmd 停止，再重新运行。\n"
                "详情见 x/runtime-state/launcher.log 和 last-error.txt。");
    };
    QObject::connect(process, &QProcess::errorOccurred, &window, [complete](QProcess::ProcessError error) {
        if (error == QProcess::FailedToStart) complete(false);
    });
    QObject::connect(process, &QProcess::finished, &window, [complete](int code, QProcess::ExitStatus status) {
        complete(status == QProcess::NormalExit && code == 0);
    });
    process->start(python, {QDir::cleanPath(launcher), QDir::cleanPath(resources), "--services-only", "--from-ide"});
}
#endif

int main(int argc, char *argv[])
{
    QApplication a(argc, argv);
    installLogRedaction();
    QStringList arguments = a.arguments();

    // 带--check-dev-db启动时，只检查新库连接，不打开原窗口或访问旧库。
    if (arguments.contains("--check-dev-db") == true) {
        QString executableDirectory = QCoreApplication::applicationDirPath();
        QDir directory(executableDirectory);
        QString path = directory.filePath("../NebulaVision/config/viewer.local.json");

        // 测试时可用--dev-db-config 配置路径，指定另一份配置文件。
        int option = arguments.indexOf("--dev-db-config");
        if (option >= 0) {
            if (option + 1 < arguments.size()) {
                path = arguments.at(option + 1);
            }
        }

        DevDbConnection connection;
        QString error;
        bool success = connection.open(path, &error);
        if (success == false) {
            qWarning().noquote() << error;
            return 2; // 非0退出码表示检查失败。
        }
        qInfo() << "Connected to nebulavision_dev with dedicated read-only account";
        return 0; // 检查成功；connection离开作用域时自动释放连接。
    }

    // 普通启动仍使用原窗口。阶段2再把新库查询接入页面。
    auto &window = WinManager::getInstence()->mainWidget;
    window.show();
#ifdef NEBULA_LOCAL_DEBUG
    prepareLocalServices(window);
#endif
    int result = a.exec();

    // 在QApplication销毁之前释放窗口和原数据库连接。
    WinManager::releaseInstence();
    DbConn::releaseInstence();
    return result;
}

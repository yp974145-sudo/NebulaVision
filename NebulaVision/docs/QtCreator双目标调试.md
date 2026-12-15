# NebulaVision 第一次调试前后端

## 先看两个入口

在 Qt Creator 20 中打开仓库根目录 CMakeLists.txt。选 Desktop Qt 6.11.2 MinGW 64-bit，勾选 Debug。这里使用 build/cmake-mingw-debug 保存日常构建文件，避开旧版 qmake 目录。按 Ctrl+B 构建工程。

按 Ctrl+T，在“运行”一列选择目标。class15 从根目录 main.cpp 启动窗口，nebulavision_server 从 backend/main.cpp 启动 HTTP 服务。点开代码文件只会切换编辑器，运行目标要单独选。

## 第一次断点练习

1. 关闭演示客户端，用同级 x 目录的“停止后端.cmd”停止演示后台。若从 Qt Creator 手动启动了后台，在其中单独停止。

2. 选 nebulavision_server，打开 Source Files 下的 backend/main.cpp。单击第 8 行左侧空白处，按 F5。停在 QCoreApplication 时，程序还没有监听端口。按 F10 走一步，观察下一行怎样取配置路径。

3. 继续运行到第 17 行完成监听后，再访问 http://127.0.0.1:18880/health。返回 ok 只表示 HTTP 服务能响应。不要在断点暂停时等请求返回。

4. 停止调试，切换到 class15，在根目录 main.cpp 的 QApplication a(argc, argv) 这一行重复练习。QApplication 负责界面，后端的 QCoreApplication 负责无界面事件循环。

## 两种启动方式

日常运行选 class15，按 Ctrl+R，调试按 F5。Windows 本机 MinGW Debug 在配置时检测到 bin-qt6 的 MySQL 驱动和同级 x/start-demo.ps1 后，会先构建 API。main.cpp 的 prepareLocalServices 在显示主窗口后通过 QProcess 异步调用 demo_launcher.py --services-only --from-ide，等待标题中的后台检查提示消失再登录。退出客户端后服务继续运行，方便再次调试。要重新链接后端或单独调试后端，先用 x 目录的“停止后端.cmd”停止这套服务。

如果手动运行了 nebulavision_server，客户端会复用已响应的本机 API，不再拉起配套服务。设置 NEBULAVISION_API_URL 可以跳过自动启动。只读数据库检查、qmake 和发布配置不受影响。也可以先退出独立进程，构建两端后双击 scripts/start-debug.cmd。它依赖本机已有的 x 目录、MySQL、驱动与私有配置。关闭窗口后用 x 里的“停止后端.cmd”收尾。

## 工程和脚本怎样配合

CMakeLists.txt 的两条 add_executable 原本就定义了两个程序。本次补全后端头文件清单，便于浏览声明。具体实现仍在对应的 .cpp 中。以 apiserver.h 和 apiserver.cpp 为例，前者声明 ApiServer，后者注册 /health 和业务路由。

在 Windows MinGW 且存在 bin-qt6/sqldrivers/qsqlmysql.dll 时，RUNTIME_OUTPUT_DIRECTORY_DEBUG 把两端放入 bin-qt6。DEBUG_POSTFIX 给文件名加上 _cmake_debug，避免覆盖原程序。其他环境保留默认输出，需自行配置驱动和运行路径。

## 从双击到启动

新增 scripts/start-debug.cmd 先检查两个文件，再通过 setlocal 限定变量的作用范围。NEBULAVISION_CMAKE_DEBUG=1 随子进程传给已有的 start-demo.ps1 和 Python 启动器。普通演示没有这个变量，继续使用原文件名。

新增 scripts/demo_program.py 的 program(name) 接收程序名，返回路径。scripts/local_demo.py 在 spawn 和 open_client 中分别启动后端和客户端。二者是独立进程，各有主线程，通过 HTTP 传数据。

scripts/demo_launcher.py 等待服务就绪，校验已记录进程的身份与 API 路径，再检查 /health。local_demo.py 复用已有后台时也核对版本，发现冲突就退出。原有单独启动客户端的入口仍能连接已运行的 API。

## 这次验证了什么

Qt Creator 工程树和运行列表均显示两个目标。MinGW Debug 构建成功，GDB 命中两个入口。隔离配置下 /health 返回 200，客户端 --check-dev-db 只读检查退出码为 0。模拟测试覆盖缺文件、变量传递和后台版本冲突。

2026-12-15 补测：先停止托管后台，分别从 Qt Creator 通过 F5 和 Ctrl+R 启动 class15。两轮均打开监控系统主页面，状态文件显示 ready=true，API 为 nebulavision_server_cmake_debug.exe。启动器进程单独清除 PYTHONHOME 和 PYTHONPATH，避免继承调试器的 Python 环境。README.md 补充了开发入口。没有修改业务代码、账号或密码。本次未验收完整演示登录、摄像头、MSVC 和 Linux。完整启动还依赖本机外部资源。

## 面试自测与追问

1. 为什么能有两个 main？每个可执行目标分别链接，各有入口。追问：能一起运行吗？可以，两个进程通过网络请求交互，单次 F5 只调试选中的目标。

2. Qt Creator 和 CMake 分别做什么？前者负责编辑与调试，后者描述源文件、依赖和目标。追问：谁编译？本机 Kit 使用 MinGW 的 g++，GDB 负责断点。

3. 为什么改了代码却看不到变化？可能启动了旧文件。追问：怎样确认？检查构建是否成功，再核对进程路径及 _cmake_debug 后缀。脚本不会替你重新编译。

4. 后端如何找配置？backend/main.cpp 先读 NEBULAVISION_SERVER_CONFIG，再按程序所在目录寻找配置。追问：退出码 2 和 3 有何区别？前者提示配置读取或格式错误，后者表示监听失败，先检查端口占用。

5. 为什么健康检查通过仍可能无法登录？/health 直接返回状态，登录还要查询数据库。追问：怎样继续排查？从 loginwidget.cpp 的 /api/login 请求跟到 apiserver.cpp 的登录分支，观察状态码，避免展示密码和令牌。

## 小练习

先预测后端第 8 行和第 18 行哪个位置已完成监听，再分别打断点验证。第 18 行之前 listen 已成功，随后还要运行到 app.exec() 才能正常处理请求。

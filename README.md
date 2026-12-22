# NebulaVision 视频监控与告警回放

用 Qt 6 Widgets 和 C++17 构建的桌面监控项目。客户端支持四路视频预览、手势告警与关联录像回放。C++ API 按账号控制设备访问，MySQL 保存事件与录像记录，Redis 记录设备心跳。

## 网络与 AI 检测

设备列表通过原生非阻塞 Socket 分批查询 Redis 心跳。检测结果的 timing 字段记录排队、适配器与 gRPC 耗时。录像检测使用独立双线程池，校验任务编号、模拟标志与 ONNX 模型版本。详见[网络与检测回归](NebulaVision/docs/network-ai.md)。

## 断流与监控指标

普通 FFmpeg 预览通道的标题每秒显示实际呈现帧率和本次连接累计覆盖的帧数。覆盖指界面尚未取走旧帧时解码线程用新帧替换它，不能当作网络丢包率。嵌入式实时检测使用独立视图。

连续 5 秒拼不出完整画面时结束解码。RTSP 重连间隔依次为 1、2、4、8 秒，最多 8 秒。持续显示至少 3 秒且达到 15 帧再重置退避。用 CMake 打开 NEBULAVISION_LOCAL_CHECKS，构建 stream_check 并运行 ctest -R stream_check。测试使用模拟 RGB 子进程，无需摄像头。

## 四路预览实测

每路使用独立的 FFmpeg 进程解码。工作线程读满一帧后通知界面，界面忙时只保留最新画面，避免恢复后逐帧追赶。

| 同机对照 | 原版 f90faab | 优化后 |
| --- | ---: | ---: |
| 每路平均预览帧率 | 13.46 fps | 14.97 fps |
| 正常播放期间四路合计覆盖帧数 | 184 | 4 |
| 界面阻塞 1 秒后每路待取帧数 | 1 | 1 |

Windows Release 离屏测试。四个播放器读取同一段本地 720p 视频，每路目标 640×360、15 fps。每版测三轮，每轮预热 2 秒后计数约 10 秒。帧率按界面更新信号计算，未测物理屏幕刷新率或四台网络摄像头的端到端延迟。[查看逐轮数据与复现步骤](NebulaVision/docs/四路预览优化与演示.md)

## 一分钟演示

1. 启动下方的 `class15` 客户端并登录，进入监控页。选择“四画面”，在“画面位置”依次选通道 1～4，用“打开视频文件”分别加载同一段有明显运动的长视频。
2. 选中通道 1，点击“暂停当前”，观察其他三路继续播放。点击“继续当前”，再切换“单画面”和“四画面”。
3. 点“停止当前”，确认其他通道仍在播放，最后点“全部停止”。如果演示账号已有告警录像，可在事件列表双击有录像的事件回放，再选无录像事件检查旧画面是否清空。

客户端从 `main.cpp` 启动，预览逻辑见 [FFmpeg 播放器](player/ffmpegplayer.cpp)，服务端见 [监控接口](backend/monitor)，检测服务位于 `detector`。另见[监控接口分层与性能实测](NebulaVision/docs/监控分层与性能实测.md)。

## Windows 本机调试

[第一次调试前后端](NebulaVision/docs/QtCreator双目标调试.md)。选 Qt 6.11.2 MinGW 64 位 Debug，按 Ctrl+B 构建，Ctrl+T 切换 `class15` 和 `nebulavision_server`。想看监控界面，请选 **class15** 后按 Ctrl+R 或 F5。Windows 本机 MinGW Debug 构建在已有 bin-qt6 驱动与同级 x 运行环境时会检查并按需启动后台。窗口标题恢复为“监控系统主页面”后再登录。选 nebulavision_server 只启动 API，没有界面。构建后也可用 `scripts/start-debug.cmd` 启动整套调试版。切换版本前关闭客户端并停止旧后台。原演示脚本仍使用 qmake 程序。

`scripts/start-debug.cmd --services-only` 只启动后台，`scripts/start-debug.cmd --stop` 停止托管服务。可用 `NEBULAVISION_RESOURCES_ROOT` 和 `NEBULAVISION_AGENT_PYTHON` 指定资源根目录和 Python 可执行文件的绝对路径，设置后重新配置 CMake。仍需准备数据库、Qt/MySQL 驱动、私有配置、模型和媒体工具。

## 文档从这里看

- [登录接口分层](NebulaVision/docs/登录接口分层.md) 从登录按钮跟到服务端、MySQL 和会话校验。

- [心跳、告警恢复和录像诊断](NebulaVision/docs/心跳与录像恢复.md) 记录故障复现、代码路线、回归结果及限制。

- [报告与学习文档目录](NebulaVision/docs/README.md)：设计报告、阶段讲解、面试问答、迁移和问题修复。
- [Word 文档](NebulaVision/docs/Word)：阶段 2–19、Qt6 迁移及后续功能改造的代码讲解与面试问答。
- [异常录像与独立回放](NebulaVision/docs/异常录像与独立回放_代码讲解与面试问答.md)：自动保存手势异常短片、事件关联、进度条和倍速。
- [设备嵌入与手势入库](NebulaVision/docs/设备嵌入与手势入库_代码讲解与面试问答.md)：统一设备列表、通道内显示、事件入库和网络设备接入边界。
- [Linux云端运行验收](NebulaVision/docs/Linux云端运行验收_代码讲解与面试问答.md)：Ubuntu24.04上的真实服务、模型、GUI与恢复验证，以及明确未测项。
- [录像重试与编号修复](NebulaVision/docs/录像重试与编号修复_代码讲解与面试问答.md)：当前会话重试、待上传信息恢复、清空旧回放与连续显示序号。
- [阶段路线](NebulaVision/docs/沿原源码升级_任务与面试路线.md)：阶段规划，完成情况应结合代码与验收记录核对。

`NebulaVision/README.md`描述的是早期独立基础验证版，不能代替当前原项目的实现说明。

## 当前实现和边界

当前原程序接入 Qt6 HTTP Server API、业务登录与资源权限、MediaMTX 授权媒体、短片录像和回放、Redis 心跳与限流，以及通过本机 Python 适配器调用 gRPC 检测服务。真实 YOLO ONNX 模型对录像抽帧进行人员检测，事件可关联录像证据。

监控页已将本机摄像头与RTSP实时画面嵌入通道，持续采样显示YOLO人员、OpenCV人脸位置和MediaPipe手势。张开手掌达到阈值并连续三次时保存业务事件，自动采集报警前最多3秒及报警后5秒的无声短片，服务端校验后关联到事件。回放页使用独立播放器，支持进度条、拖动和0.5至2倍速，不覆盖监控通道。旧事件可能没有录像；人脸检测不包含身份识别。后台使用独立命令窗口显示状态与脱敏日志。最新操作与验证见上方两篇改造说明，早期文档保留为历史记录。

实际采用 Qt HTTP Server、MediaMTX 和 Python gRPC 适配，不能宣称采用 Drogon、ZLMediaKit 或原生 C++ gRPC。当前为本机开发验证：录像是有时长限制的短片，检测是单帧抽样与区域规则，不代表全天连续录像、连续轨迹检测或生产部署完成。

阶段17已加入LangGraph只读查询、checkpoint恢复和证据模板报告；阶段18已加入本机中文嵌入模型与Qdrant文档检索，原Qt窗口完整调用链已验证。DeepSeek生成适配、原窗口密钥设置和失败处理已接入，需配置本机API Key后完成真实平台联调，详见[DeepSeek接入说明](NebulaVision/docs/DeepSeek接入与面试问答.md)。阶段19已验证Windows CMake构建与服务管理器两轮启动停止；后续Ubuntu24.04云端已通过编译、数据库权限、真实模型、异常录像、回放和恢复测试，见[真实运行记录](https://github.com/yp974145-sudo/NebulaVision/actions/runs/41626708098)。Linux实体摄像头、MediaMTX网络中继、Agent完整流程、MSVC、Compose和完整分发仍未验收。

## 构建和本机资源

保留的 qmake 路线使用 Qt6 MinGW 64 位 Kit 构建根目录 `class15.pro`；API 服务构建 `backend/server.pro`。检测服务依赖、模型来源及配置见 `detector` 中的说明和清单。

仓库保留配置样例、数据库迁移、源码和可复现测试；机器专用路径需要根据实际环境调整。运行需要自行准备本机 MySQL、新库及业务账号、媒体工具、Redis、Python 依赖和模型。当前 Windows 启动管理器 `scripts/local_demo.py`还依赖本机外部资源目录，不能只克隆仓库就直接运行。

数据库密码、应用账号密码、签名密钥及 RPC 密钥保存在被忽略的本地配置或环境变量中，不随仓库提供。配置示例不能代替本机真实配置。原库 `smart_monitor`与新库 `nebulavision_dev`分开保留。

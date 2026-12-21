# 设备心跳与 AI 检测调度

## 为什么一次查 129 个状态

原先列表逐台连接 Redis 并等待 GET。现在 cameraservice.cpp 按已授权设备的顺序生成键，redisclient.cpp 用一个请求内的 QTcpSocket 每批发送至多 128 条 GET。129 条恰好跨批，测试服务只接收一条连接，先等待 128 条命令再回复，随后在同一连接上等待最后一条。这里统计的是心跳查询连接，不包括接口限流。命令数仍为 129，未测线上延迟。

TCP 的一次读取可能只包含半个长度头，也可能包含几条回复。Session::next 保留未消费字节，先找 CRLF，再按字节长度读取正文和尾部 CRLF。只支持所需 RESP2 子集。只有 online 返回在线，空键返回离线。单条 Redis 错误保留该位置为未知，畸形帧或断流则保留已确认结果，剩余项为未知。连接上限 300 ms，整次会话共享 1100 ms 预算。仍使用工作线程阻塞 I/O，未引入原生 epoll。断线后不自动重发有副作用的命令。

## 为什么要把排队和执行分开

单进程 API 在互斥区检查数据库中 queued 和 running 总量，达到 8 时返回 429，查询失败返回 503。检测任务离开全局线程池，在专用线程池等待执行。两个执行位与 Python 检测器相匹配。其他调用方、RPC 超时、数据库或模型故障仍可能导致失败。退出时先等全局任务，再等待检测池。重启沿用 SERVER_RESTARTED 标记，不提供持久化重投。

成功回包必须属于当前 jobId，携带布尔 synthetic 和检测数组。test 仅接受模拟结果，onnx 仅接受真实结果且版本必须与配置一致。原有框坐标和置信度校验仍在 detectionjobs.cpp 中。此改动不改变模型权重。

## 本地回归

在能找到 Qt 6.11 和编译器的环境中运行以下命令。

```sh
cmake -S . -B build-net -G Ninja -DCMAKE_BUILD_TYPE=Release -DNEBULAVISION_LOCAL_CHECKS=ON
cmake --build build-net --target nebulavision_server network_ai_check
ctest --test-dir build-net -R network_ai_check --repeat until-fail:3 --output-on-failure
python -B tests/heartbeat_check.py
python -B tests/deepseek_check.py
```

默认 CTest 用本机 TCP 测试服务覆盖分片、合包、异常长度、断线和超时，用 8 个模拟任务验证两个执行位。它不连接业务数据库。可选验证使用单独的测试 Redis 实例，先设置 nv:test:online 为 online，确保 nv:test:absent 不存在，再运行 network_ai_check --redis 端口号。模型校验入口为 network_ai_check --onnx 回包文件 模型版本，要求来自 job-7 的真实非空检测结果，JSON 格式见 detector/rpc_client.py。

Windows Qt 6.11.2 MinGW 本机开发版本连续三轮通过。另用 person-demo.mp4 在 0.3 秒抽帧，YOLOv5n ONNX CPU 推理阈值 0.25，得到两个行人框，经 Protobuf 往返和适配器格式转换后通过 C++ 回包校验。此项为分段验证，未覆盖独立 gRPC 传输、真实 Redis 或 MySQL 落库。工作区断开后依据相同基线恢复的分支尚需重新构建。

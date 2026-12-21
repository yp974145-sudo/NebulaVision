# 设备心跳与 AI 检测调度

## 为什么一次查 129 个状态

原先列表逐台连接 Redis 并等待 GET。现在 cameraservice.cpp 按已授权设备的顺序生成键，redisclient.cpp 用一个请求内的原生 TCP 连接 每批发送至多 128 条 GET。129 条恰好跨批，测试服务只接收一条连接，先等待 128 条命令再回复，随后在同一连接上等待最后一条。这里统计的是心跳查询连接，不包括接口限流。命令数仍为 129，未测线上延迟。

TCP 的一次读取可能只包含半个长度头，也可能包含几条回复。Session::next 保留未消费字节，先找 CRLF，再按字节长度读取正文和尾部 CRLF。只支持所需 RESP2 子集。只有 online 返回在线，空键返回离线。单条 Redis 错误保留该位置为未知，畸形帧或断流则保留已确认结果，剩余项为未知。连接上限 300 ms，整次会话共享 1100 ms 预算。套接字使用非阻塞模式，单个工作线程在 poll 或 WSAPoll 中等待就绪。每个请求只管理一个套接字，没有引入 epoll。断线后不自动重发有副作用的命令。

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

Windows Qt 6.11.2 MinGW 本机开发版本连续三轮通过。另用 person-demo.mp4 在 0.3 秒抽帧，YOLOv5n ONNX CPU 推理阈值 0.25，得到两个行人框，经 Protobuf 往返和适配器格式转换后通过 C++ 回包校验。此项为分段验证，未覆盖独立 gRPC 传输、真实 Redis 或 MySQL 落库。恢复后本机源码树与 GitHub 6b6b1e9 一致，该基线 Linux 验收也已通过。

## 原生 Socket 与推理耗时

backend/loopbacktcp.h 只允许连接 IPv4 回环地址。Linux 使用 SOCK_NONBLOCK、SOCK_CLOEXEC 和 MSG_NOSIGNAL，Windows 使用 Winsock 的 FIONBIO。连接可写后还要查 SO_ERROR。sendAll 按实际发送量前进，暂不可写时等待；recv 返回零表示对端关闭。套接字归单个不可复制的对象所有，析构时释放。Qt HTTP 入口不变。

Windows Qt 6.11.2 Release 下 network_ai_check 连续三轮通过，包含 150000 字节 ECHO 往返和无效端口测试。每轮使用本机 TCP 测试端。测试耗时不能当成业务吞吐量。

在已配置检测依赖的环境运行以下命令可单独验证 FFmpeg、ONNX、Protobuf 和 C++ 回包校验。示例视频应在 0.3 秒有可见行人。

~~~sh
python -B tests/onnx_reply_check.py build-net/network_ai_check MODEL.onnx SAMPLE.mp4 ffmpeg
~~~

Windows 请给可执行文件加 .exe 后缀。GET /api/detections/job?id=任务编号 的成功结果新增 result.timing。queueMs 从投递线程池到开始执行，adapterMs 从准备进程到读取并校验回包，rpcMs 从 Python 发起调用到结果转换完成，包含服务端处理。rpcMs 是 adapterMs 的一部分，不能相加。数据库访问、HTTP 往返和客户端轮询不在这些计时中。失败时或旧适配器可能没有 rpcMs。排队长时先检查积压，adapterMs 明显大于 rpcMs 时再评估常驻适配器。

## 文档检索如何验证

agent/retrieval.py 只处理白名单内的 7 份技术文档。使用 BGE 中文模型生成 512 维向量，Qdrant 本地检索返回最多 3 条达到 0.5 阈值的公开结果。新建隔离索引时当前文档共切出 70 段。这个样本用于验证业务规则，不能据此推断大规模搜索性能。

Windows 检出可能将 LF 转换成 CRLF，导致字节摘要不同。查询时接受当前文件原始字节和统一 LF、CRLF 两种形式。按来源名与版本成对过滤，并且要求公开可见，避免旧内容占满前三位。展示前再次读取来源版本。实际改字、删除文件仍会使旧证据失效；内容变更后应重建索引。

配置 agent 和 rag-python 的 Python 导入路径后，运行 python -B tests/retrieval_check.py 资源目录 空白临时目录 NebulaVision/docs。回归使用索引副本，检查登录、Redis、录像三道来源题，插入一条私有结果与三条过期高分结果，验证换行变化、内容修改和来源删除。

## 录像按字节读取

GET /api/recordings/file?id=录像编号 沿用原来的登录、录像归属、ready 状态与 64 MiB 限制。未带 Range 时仍返回 200。下列示例假定文件有 1000 字节。

| Range | 状态 | Content-Range |
| --- | --- | --- |
| bytes=0-511 | 206 | bytes 0-511/1000 |
| bytes=512- | 206 | bytes 512-999/1000 |
| bytes=-32 | 206 | bytes 968-999/1000 |
| bytes=1000- | 416 | bytes */1000 |

偏移从 0 开始，右端点算在内。只支持单区间，多个区间返回 416。未知单位或带 If-Range 时回退到完整下载，收到 200 时调用方必须覆盖旧数据。当前没有强版本标识，不能保证跨版本拼接安全。客户端仍然整段下载，不会自动续传。每次只读取所请求区间，响应仍在内存组装。

启用 NEBULAVISION_LOCAL_CHECKS 后构建 recording_range_check，再运行 ctest --test-dir build-net -R recording_range_check --output-on-failure。测试通过本机 HTTP 取回前四字节和剩余内容，比对拼接结果与原文件，覆盖异常范围、缺失和超限文件。tests/linux_acceptance.py 另用真实录像验证鉴权、区间、拼接和 If-Range 回退。

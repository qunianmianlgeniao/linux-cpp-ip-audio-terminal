# Linux C++ IP 音频传输终端

这是一个基于 Linux C++17、POSIX Socket、ALSA 和 CMake 实现的 UDP 音频传输项目。项目包含确定性的 WAV 文件传输链路和实时 ALSA 音频链路。

## 核心参数

| 参数 | 配置 |
|---|---|
| 音频格式 | 48 kHz、16 bit、单声道 PCM |
| 音频帧长 | 10 ms |
| 每包采样点 | 480 |
| 每包 PCM 负载 | 960 字节 |
| 传输协议 | UDP/IPv4 |
| 封包方式 | 1 个音频帧对应 1 个 UDP 数据报 |
| 5 秒音频包数 | 500 |

每包负载计算：

```text
48,000 × 0.010 × 2 = 960 字节
```

960 字节 PCM 负载加上协议头后仍小于常见以太网 MTU，可避免因音频负载过大造成 IP 分片。

## 已实现功能

- `audio_sender`：读取 WAV 文件，按 10 ms 分帧并通过 UDP 发送。
- `audio_receiver`：接收 UDP 音频包，按顺序重建 WAV 文件。
- `realtime_audio_sender`：从 ALSA 设备采集 PCM 并实时发送。
- `realtime_audio_receiver`：接收 PCM 并写入 ALSA 播放设备。
- 基于序号统计丢包、乱序、重复包和非法包。
- 检测到序号缺口时插入等长静音，保持播放时间线连续。
- 使用 `LAST_PACKET` 标记确定性结束音频流。

## 构建

安装依赖：

```bash
sudo apt update
sudo apt install -y build-essential cmake python3 libasound2-dev alsa-utils
```

配置并构建：

```bash
cmake -S . -B build -DCMAKE_BUILD_TYPE=Debug
cmake --build build --parallel
```

可执行程序生成在 `build/bin/`。

## WAV 文件回环演示

终端 1 启动接收端：

```bash
./build/bin/audio_receiver 50000 samples/output.wav
```

终端 2 启动发送端：

```bash
./build/bin/audio_sender 127.0.0.1 50000 /path/to/input.wav
```

输入文件必须为 48 kHz、16 bit、单声道 PCM WAV。

## 实时 ALSA 演示

终端 1 启动播放端：

```bash
./build/bin/realtime_audio_receiver 50001 default
```

终端 2 采集并发送 500 包（约 5 秒）：

```bash
./build/bin/realtime_audio_sender 127.0.0.1 50001 default 500
```

可使用 `arecord -L` 和 `aplay -L` 查看 ALSA 设备名称。

## 自动化测试

执行完整回归：

```bash
ctest --test-dir build --output-on-failure
```

| 测试项 | 验证内容 |
|---|---|
| `packet_header_round_trip` | 包头序列化与解析 |
| `alsa_null_pcm_smoke` | ALSA `null` 设备基本读写 |
| `udp_loopback_round_trip` | 5 秒 WAV→UDP→WAV 本机回环 |
| `receiver_protocol_robustness` | 接收端校验、丢包与异常包处理 |
| `realtime_null_udp_loopback` | ALSA→UDP→ALSA 软件设备回环 |

当前结果：

```text
100% tests passed, 0 tests failed out of 5
```

## 验证边界

已经验证：

- 本机 UDP 文件传输与 10 ms PCM 封包；
- 接收端序号检查、统计和丢包静音补偿；
- ALSA `null` 软件设备上的实时端点链路；
- CMake 构建和 CTest 自动化回归。

尚未验证：

- 真实麦克风和扬声器；
- 跨主机网络传输；
- 实际端到端时延及真实网络抖动；
- 生产级抖动缓冲、加密和身份认证。

当前 WSL 未向 ALSA 暴露物理声卡，因此 `null` 回环只能证明实时软件链路完整可运行，不能证明真实声卡或实际网络环境下的性能。

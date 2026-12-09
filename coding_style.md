# rk_work 代码规范：命名要让入门者一眼看懂

> 适用于 rk_work 下所有 RK3588 项目代码（1_base_work 的每一天、3_one_year_work 的 N0～N14）。
> 不管是用户手写的代码，还是 Claude 生成的代码，都按这份规范来。
> 格式（缩进、空格、对齐）交给各工程的 `.clang-format`，这份规范只管**名字**和**注释**。

---

## 1. 总原则：读代码的人是入门者

起名字之前，先问自己三个问题：

1. **它是什么？** `index` 只说了"是个序号"，`filledBufIndex` 说清了"是 buffer 的序号"。
2. **它处于什么状态？** 刚好是"写好画面的"那一块，名字里就带上 `filled`。
3. **它的单位是什么？** 时间是毫秒还是微秒？大小是字节还是像素？名字里带上 `Ms`、`Bytes`。

**宁长勿缩**：`filledBufIndex` 比 `idx` 多打几个字，但读的人不用猜。名字是给人读的，编译器不在乎长短。

**一个检验方法**：把一行代码念出来，像一句话就对了。

```cpp
int filledBufIndex = dequeueBuffer(&bytesUsed);                // 取：拿到写好画面的那块的序号
encoder.encode(g_bufs[filledBufIndex].mppBuf, false, packet);  // 编：编码这块
queueBuffer(filledBufIndex);                                   // 还：把这块还回去
```

---

## 2. 各类名字的写法

照现有代码里已经用得最多的写法定下来（Day 1 的 `MppEncoder`、`EncodePipeline`，Day 3 的 `main.cpp`）：

| 类别 | 写法 | 例子 | 说明 |
|---|---|---|---|
| 文件、目录 | `snake_case` | `mpp_encoder.cpp`、`find_camera.h`、`src/encoder/` | 全小写，下划线分隔 |
| 类、结构体、枚举类型 | `PascalCase`，**名词** | `MppEncoder`、`EncoderConfig`、`EncodedPacket`、`CameraNode` | 每个单词首字母大写 |
| 函数、方法 | `camelCase`，**动词开头** | `queueBuffer`、`dequeueBuffer`、`getHeader`、`readFrame` | 名字说清"做了什么"；MPP、V4L2 等库的 API 保持原样（`mpp_create`） |
| 局部变量、函数参数 | `camelCase` | `filledBufIndex`、`bytesUsed`、`frameBuffer` | 第一个单词小写，后面首字母大写 |
| 类的私有成员变量 | `camelCase`（结尾**不加**下划线） | `encoderCtx`、`encoderApi`、`encoderCfg` | 参数不要和成员同名，参数叫 `requestedXxx` |
| 结构体的公开字段 | `camelCase`（不加下划线） | `horStride`、`dmaFd`、`isKeyFrame`、`mainPath` | |
| 常量 | `k` + `PascalCase` | `kBufCount`、`kFrames`、`kOutputFilePath` | |
| 全局变量（只在 main.cpp 面条代码里用） | `g_` + `camelCase` | `g_videoFd`、`g_bufs`、`g_out` | 一眼看出"这是全局的"。整理成类以后应该消失 |
| 宏 | `UPPER_SNAKE_CASE` | `V4L2_CHECK`、`CHECK`、`LOGI` | 能用函数就不用宏 |

> 2026-11-11 起（Day 5 开始）：函数和变量都用 `camelCase`，靠**动词开头**区分"这是动作"还是"这是东西"：`getHorStride()` 是一个方法，`horStride` 是一个值。私有成员不加 `_`，所以参数不能和成员同名：`chunkSizeBytes = chunkSizeBytes;` 是参数自己赋给自己，成员一直是 0，编译还不报错。参数统一叫 `requestedXxx`（`requestedChunkSizeBytes`），CMake 加 `-Wshadow`，同名时编译器会警告（`this->` 写对了它也照样警告，所以干脆不同名）。Day 1～4 已提交的代码还是 `snake_case` 函数和 `camelCase_` 成员，不回头改；第 5 节的待改清单是当时针对 Day 3 代码写的，保持原样。

---

## 3. 具体规则

### 3.1 名字要带上"状态"

同一种东西处于不同阶段时，名字要区分开：

| 不好 | 好 | 为什么 |
|---|---|---|
| `index` | `filledBufIndex` | DQBUF 拿到的一定是摄像头**写好**的那块 |
| `buf` | `emptyBuf` / `filledBuf` | 空的还是写好的，处理方式完全不同 |
| `packet` | `encodedPacket` | 已经压缩好的码流 |

### 3.2 名字要带上"单位"

| 不好 | 好 |
|---|---|
| `timeout` | `timeoutMs` |
| `waitTime` | `dqbufWaitUs` |
| `size` | `sizeBytes`，或者已有的 `bytesUsed`、`sizeImage` |
| `rate` | `fps`、`bitrateBps` |

### 3.3 序号、个数、大小，用固定的词

| 意思 | 用这个词 | 例子 |
|---|---|---|
| 第几个（从 0 开始） | `Index` | `filledBufIndex`、`frameIndex` |
| 一共几个 | `Count` | `kBufCount`、`frameCount` |
| 多少字节 | `Bytes` / `Size` / `Length` | `bytesUsed`、`bufInfo.size` |
| 多少像素 | `Width` / `Height` / `Stride` | `horStride`、`verStride` |

**不要**用 `idx`、`num`、`cnt`、`n` 这类缩写。

### 3.4 bool 要读起来像一个"是不是"的问题

| 不好 | 好 |
|---|---|
| `streaming` | `isStreaming` |
| `camera` | `hasCamera` |
| `eos` | `isEos`（或者 `reachedEos`） |
| `notReady` | `isReady`（不要用否定的名字，`!notReady` 很绕） |

前缀用 `is`、`has`、`can`、`should`。

### 3.5 函数名要说清"做了什么"，而且要说实话

| 不好 | 好 | 为什么 |
|---|---|---|
| `getCameraInfo()` | `printCameraInfo()` | 它并不返回信息，只是打印。`get` 会让人以为能拿到返回值 |
| `clearUp()` | `releaseResources()` | `clear up` 在英语里是"天放晴"或"收拾整理"，"释放资源"一般说 `clean up` 或 `release` |
| `process()`、`handle()`、`doWork()` | 写具体做了什么：`encodeOneFrame()` | 太空泛，读的人还得进去看 |

返回 `bool` 的函数，名字要能接上"成功了吗"：`init()`、`open()`、`getHeader()` 都可以。

### 3.6 同一个东西，全工程只用一个名字

| 东西 | 统一叫 | 不要再叫 |
|---|---|---|
| `struct v4l2_buffer` 变量 | `v4l2Buf` | `buf`、`v4l2_buffer`、`v4_l2_buffer` |
| 文件描述符 | 以 `Fd` 结尾：`videoFd`、`dmaFd` | `fd1`、`handle` |
| MPP 的 buffer | 以 `Buf` 结尾：`mppBuf`、`frameBuf` | |
| 摄像头设备路径 | `devicePath` / `kDevice` | `dev`、`name` |

### 3.7 V4L2 / MPP 结构体的局部变量：用类型名去掉前缀

官方示例代码爱用 `cap`、`fmt`、`req`、`exp` 这种极短的名字，入门时看着像暗号。按"类型名去掉 `v4l2_` 前缀"来起名：

| 类型 | 变量名 | 不用 |
|---|---|---|
| `v4l2_capability` | `capability` | `cap` |
| `v4l2_format` | `format` | `fmt` |
| `v4l2_requestbuffers` | `requestBufs` | `req` |
| `v4l2_buffer` | `v4l2Buf` | `buf`（太泛，和 `g_bufs` 分不清） |
| `v4l2_exportbuffer` | `exportBuf` | `exp`（容易看成"指数"exp） |
| `v4l2_plane[]` | `planes` | |
| `MppBufferInfo` | `bufInfo` | `info` |

### 3.8 缩写白名单

**只有**下面这些缩写可以直接用，因为它们是这个领域的通用词，文档、源码里到处都是：

| 缩写 | 全称 | | 缩写 | 全称 |
|---|---|---|---|---|
| `fd` | file descriptor | | `ctx` | context |
| `buf` / `Buf` | buffer（只能出现在词组里，如 `mppBuf`） | | `cfg` | config |
| `fps` | frames per second | | `ret` | return value（只用于接返回码） |
| `MPP`、`V4L2`、`DMA`、`ISP` | 硬件 / 框架名 | | `SPS`、`PPS`、`EOS` | H.264 术语 |
| `NV12`、`YUV`、`UV` | 像素格式 | | `I` / `P` 帧 | 帧类型 |

白名单以外的缩写，写全称。

### 3.9 循环变量

- 循环体很短、`i` 只是用来数数时，可以用 `i`。
- 循环体超过十来行，或者 `i` 本身有含义（第几帧、第几块 buffer），就起个有意义的名字：
  ```cpp
  for (int frameIndex = 0; frameIndex < kFrames; ++frameIndex)   // 第几帧
  for (int bufIndex = 0; bufIndex < kBufCount; ++bufIndex)       // 第几块 buffer
  ```

### 3.10 不要起没意义的名字

**禁止**：`tmp`、`temp`、`data1`、`a`、`b`、`flag`、`caseOne`、`caseTwo`、`test`、`foo`。

例如 `main.cpp` 里的：
```cpp
__u32 caseOne = cap.capabilities & V4L2_CAP_VIDEO_CAPTURE_MPLANE;   // ❌ caseOne 是什么？
__u32 caseTwo = cap.capabilities & V4L2_CAP_STREAMING;

bool supportsMultiplane = capability.capabilities & V4L2_CAP_VIDEO_CAPTURE_MPLANE;   // ✅
bool supportsStreaming  = capability.capabilities & V4L2_CAP_STREAMING;
```

### 3.11 智能指针变量以 `Ptr` 结尾

2026-11-12 用户定。类型是 `std::unique_ptr`，或者是它的别名（`MppPacketPtr`、`MppFramePtr`、`MppBufferPtr`、`MppBufferGroupPtr`、`FilePtr`……），这样的局部变量、成员变量和参数，名字都以 `Ptr` 结尾：

```cpp
MppPacket rawPacket = nullptr;               // 裸句柄：MPP 的 void*，不加 Ptr
mpp_packet_init(&rawPacket, data, size);
MppPacketPtr packetPtr(rawPacket);           // ✅ 智能指针：析构时自动 mpp_packet_deinit
MppPacketPtr packet(rawPacket);              // ❌ 看名字以为是裸的 MppPacket

decoderApi->decode_put_packet(decoderCtx, packetPtr.get());   // 传给 MPP API 时要 .get() 取出裸句柄
```

**为什么**：同一段代码里，常常同时有裸句柄和包装过的智能指针。名字一样的话，读的人分不清哪个会自动释放、哪个要 `.get()`。

- 成员也一样：`MppBufferGroupPtr frameGroupPtr;`、`FilePtr filePtr;`
- 返回智能指针的函数名不用加 `Ptr`（`allocNv12Buffer`），接住返回值的变量加：`MppBufferPtr nv12BufPtr = allocNv12Buffer(...);`
- 裸句柄（`MppFrame`、`MppPacket`、`FILE*`）不加 `Ptr`
- 拼写：是 `Ptr`（pointer），不是 `Prt`。2026-12-08 N0 里出现过 `channelPrt`、`mosaicGroupPrt`；一组智能指针用复数 `channelPtrs`

### 3.12 动词表：同一个动词，全工程只表示一种动作

2026-12-08 用户定。函数名的第一个词决定了读的人怎么猜它的行为，所以每个动词的意思固定下来：

| 动词 | 只表示 | 例子 | 不要用来表示 |
|---|---|---|---|
| `make` | 算出一个值或描述并返回，**不申请资源** | `makeAlignedNv12Picture`（只算宽高、stride，没有 buffer） | 申请内存 |
| `alloc` | 申请内存 / buffer，返回值**要释放**（一般是智能指针） | `allocNv12Buffer` | 只算数 |
| `fill` | 往**输出参数的字段**里填值，不碰像素 | `fillNv12Picture`（buffer、宽高从解码帧里读出来） | 改像素 |
| `paint` | 改**像素内容** | `paintNv12PictureToBlack` | 填字段 |
| `compose` | 把几路画面拼成一张大图 | `composeNextMosaic`、`composeMosaicByClock` | |
| `get` | 返回一个值，**没有副作用** | `getMosaicPicture`、`getPositionUs` | 打印、会改状态的操作 |
| `print` | 只打印，不返回信息 | `printCameraInfo` | |
| `read` / `write` | 从文件、流、设备读 / 写字节 | `StreamFileReader::readChunk`、`StreamFileWriter::writeBytes` | 从结构体里取字段（那是 `get` / `fill`）；**产出解码后的画面**（那是 `decode`，见 3.14 的 `Frame`）。`read` 的宾语只能是 `Chunk`、`Packet`、`Bytes` |
| `decode` / `encode` | 驱动编解码器干活：为了交出一帧（或编完一张），中间可能读好几块、送好几次 | `DecodeStage::decodeNextFrame`、`EncodeStage::encodePicture` | 只从编解码器取走现成的结果（那是 `take`） |
| `open` / `close` | 拿到 / 交还一个要配对释放的东西（文件、设备、编解码器） | `EncodeStage::open` | |
| `run` | 一个里程碑或一整条流水线的入口，返回 `0` / `1` | `runM3EncodeMosaic`、`runMosaicEncodePipeline` | 一个小步骤 |
| `put` / `take` | 把数据交给编解码器 / 从编解码器取走（取走后归调用者，编解码器那边就没了），和 MPP 的 `decode_put_packet`、`decode_get_frame` 对应 | `MppDecoder::putPacket`、`MppDecoder::takeFrame`、`MppEncoder::takeStreamHeader` | 没有副作用的读取（那是 `get`） |

新动词第一次出现时，在这张表里加一行。

### 3.13 函数名只说它自己做的事，不说整个系统的目的

| 不好 | 好 | 为什么 |
|---|---|---|
| `runM4ShowMosaic()` | `runM4EncodeMosaicToFifo()` | 函数本身只把码流写进 FIFO，上屏是另一个进程 gst-launch-1.0 做的。名字写 `Show`，读的人会以为直接运行它就能看到画面 |
| `describeDecodeFrame()` | `fillNv12Picture()` | “describe”说不出它对谁做了什么；实际是往 `Nv12Picture` 里填字段 |

系统的目的（这个里程碑要让画面上屏）写在 `@note` 或文档里，不写进函数名。

### 3.14 一个词在全工程只有一个意思

| 词 | 在本项目里的意思 | 反例 |
|---|---|---|
| `Aligned` | 宽高对齐到 16（`makeAlignedNv12Picture`） | `composeAlignedMosaic` 想说“4 路按主时钟时间对齐”，入门者会以为是拼一张宽高对齐过的图 → 改成 `composeMosaicByClock` |
| `ByClock` | 由主时钟决定节奏 | |
| `To` | 做完以后变成什么、送到哪 | `paintNv12PictureToBlack`（变成黑的）、`EncodeMosaicToFifo`（送进 FIFO）。不要用 `To` 表示“格式转换”，除非真的拷贝、转换了像素 |
| `Chunk` | 从文件里按固定大小读出来的一块字节，**不管帧边界**（可能是半帧，也可能有好几帧） | `StreamFileReader::readChunk`、`pendingChunk` | |
| `Packet` | **压缩码流**（H.264 / H.265 数据），对应 `MppPacket`、FFmpeg 的 `AVPacket` | `MppDecoder::putPacket`、`encodedPacket` | 叫成 `Frame`。以后从 libavformat 拉流，`av_read_frame` 每次给的一整帧压缩数据也是 `Packet`，那一层叫 `readNextPacket`，不跟着 FFmpeg 叫 `readFrame` |
| `Frame` | **解码后的画面**，对应 `MppFrame`、FFmpeg 的 `AVFrame`。只能从解码器出来 | `MppDecoder::takeFrame`、`DecodeStage::decodeNextFrame`、`decodedFramePtr`、`FrameQueue` | `readNextFrame`：`read` 读出来的是 `Chunk` / `Packet`，不可能是 `Frame`，入门者会以为“从文件读一帧”，看不出里面在解码（2026-12-09 用户指出） |

**数据每经过一层，名字跟着它变成的东西走**：文件里读出 `Chunk` → 包成 `Packet` 送进解码器 → 解码器吐出 `Frame` → 拼成 `Mosaic` → 编码成 `Packet` → 写进文件。起名时先问：这一层手里的数据**实际是**这条链上的哪一个？

起名前先在工程里搜一下这个词，已经有别的意思就换一个。

### 3.15 名字要和数据的来源用同一个词，并带上状态

| 不好 | 好 | 为什么 |
|---|---|---|
| `nowUs` | `clockPositionUs` | 值来自 `masterClock.getPositionUs()`，用同一个词 `Position`；`now` 分不清是系统时间还是主时钟 |
| `decodeFrame`（参数） | `decodedFrame` | `decode` 是动词，`decoded` 才说明这一帧已经解码好了（3.1） |

### 3.16 文件名跟着里面最主要的东西

- 一个类一个文件：文件名是类名的 `snake_case`。`class MosaicComposeStage` → `mosaic_compose_stage.cpp`
- 里程碑入口：`app/mN_做什么.cpp`，和入口函数说同一件事。`composeMosaicByClock` 为主的 M5 → `m5_mosaic_by_clock.cpp`
- 拼写错了的文件名（如 `m5_aligined_mosaic`）发现就改，用 `git mv`，同时改 CMakeLists 和 `#include`

### 3.17 起名自查：交出去之前逐条问

1. **只看名字、不看函数体**，入门者会不会猜错它做了什么？（3.13）
2. 动词在 3.12 的表里是这个意思吗？会不会和工程里另一个函数的动词撞意思？（`fill` 填字段 vs `paint` 改像素）
3. 名字里的每个词，在工程里还有没有别的意思？（3.14）
4. 带了状态、单位吗？和数据来源是同一个词吗？（3.1、3.2、3.15）
5. 拼写对吗？（`Ptr` 不是 `Prt`，`aligned` 不是 `aligined`）全工程 `grep` 一遍旧名字，确认改干净了
6. 处理音视频数据的函数：宾语是 `Chunk` / `Packet` / `Frame` / `Mosaic` 里的哪一个？和这一层手里的数据**实际**一致吗？动词能配这个宾语吗？（3.14；`read` 配不了 `Frame`）

名字长一点没关系，但不要为了“说全”把参数已经说清的信息再写进函数名：`fillNv12Picture(decodedFrame, picture)` 比 `fillNv12PictureFromDecodedFrame(...)` 好，“从解码帧来”参数名已经说了。

---

## 4. 注释

注释的风格见 `memory/feedback_docs_style.md`，要点：

- **每个函数**（`.h` 的声明和 `.cpp` 的定义都算）都要写中文 Doxygen 注释：`/** @brief … @param … @return … @note … */`，参数和返回值一个都不能漏。
- **函数里面**按流程写：`第 1 步 取`、`第 2 步 编`……先说"做什么"，再说"为什么"。
- 写"为什么"，不只是写"是什么"。`// QBUF` 没用，`// 必须在 encode() 返回之后才还：还了以后摄像头随时会往这块写下一帧` 才有用。
- 有实测结果的写上日期和数字，例如 `2026-10-22 实测：只 QBUF 1 块时 10.3 fps`。
- 名字已经说清楚的，注释就不要重复。名字起得好，注释可以少很多。

---

## 5. 现有代码里不符合规范的地方

2026-10-22 检查 `1_base_work/day3_cam2h264/src/`，**当天已全部改完**（交叉编译 0 warning，上板 500 帧正常）：

| 位置 | 原来 | 改成 | 违反哪条 |
|---|---|---|---|
| `main.cpp` | `caseOne`、`caseTwo`（`__u32`） | `supportsMultiplane`、`supportsStreaming`（`bool`） | 3.10 |
| `main.cpp` | `getCameraInfo()` | `print_camera_info()` | 2、3.5（它只打印，不返回信息） |
| `main.cpp` | `clear_up()` | `release_resources()` | 3.5 |
| `main.cpp` | `g_streaming` | `g_isStreaming` | 3.4 |
| `main.cpp` | `cap`、`fmt`、`req`、`exp`、`buf`（QUERYBUF 那段）、`type`（STREAMON / STREAMOFF） | `capability`、`format`、`requestBufs`、`exportBuf`、`v4l2Buf`、`bufType` | 3.7 |
| `main.cpp` | `CamBuffer` | `CameraBuffer` | 3.8 |
| `main.cpp` | `release_resources()` 里的 `for (auto& g_buf : g_bufs)` | `cameraBuf` | 2（局部变量不能用 `g_` 前缀） |
| `main.cpp` | `FindCamera find_camera;` | `CameraFinder cameraFinder;` | 2 |
| `main.cpp` | `g_out` | `g_outputFile` | 3.6 |
| `main.cpp` | `kFrames`、`kSkipFrames` | `kFrameCount`、`kSkipFrameCount` | 3.3（个数用 `Count`） |
| `main.cpp` | 主循环 `for (int i …)` | `frameIndex` | 3.9 |
| `main.cpp` | `index`（DQBUF 的返回值）、`v4_l2_buffer` | `filledBufIndex`、`v4l2Buf` | 3.1、3.6 |
| `camera/find_camera.h/.cpp` | 文件名、类名 `FindCamera`、`printAllCameraInfo()`、局部变量 `req` | `camera_finder.h/.cpp`、`CameraFinder`、`print_all_camera_info()`、`linksEnum` | 2、3.7 |
| `encoder/mpp_encoder.h` | `EncodedPacket::eos` | `isEos` | 3.4 |

**文档**：描述当前代码的文档（面试会问的问题、dma_buf_fd给了谁、程序里怎么找到摄像头节点 第 5 节等）已同步改名和行号。记录当时情况的文档（验证M3代码、链接错误undefined_reference、C++小坑和常见写法、具体编码day3_cam2h264的流程）保留原来的名字，因为它们引用的是当时的代码。

Day 1、Day 2 的代码已经提交、验证过，**不回头改**。只在复制到新的一天时顺手改。

---

## 6. N0（`3_one_year_work/N0_work/n0_nvr_mosaic/src/`）的改名记录

### 6.1 2026-12-08 已改（用户确认，交叉编译通过）

| 原来 | 改成 | 违反哪条 |
|---|---|---|
| `runM4ShowMosaic` | `runM4EncodeMosaicToFifo` | 3.13 |
| `describeDecodeFrame(MppFrame decodeFrame, …)` | `fillNv12Picture(MppFrame decodedFrame, …)` | 3.12、3.13、3.15 |
| `fillNv12PictureBlack` | `paintNv12PictureToBlack` | 3.12（`fill` 已经表示填字段） |
| `composeAlignedMosaic(…, int64_t nowUs)` | `composeMosaicByClock(…, int64_t clockPositionUs)` | 3.14、3.15 |
| 参数 `channelPrt`、成员 `mosaicGroupPrt` | `channelPtrs`、`mosaicGroupPtr` | 3.11 |
| 文件 `app/m5_aligined_mosaic.cpp/.h` | `app/m5_mosaic_by_clock.cpp/.h` | 3.16 |
| 文件 `pipeline/DecodeChannel.cpp/.h` | `pipeline/decode_channel.cpp/.h`（`git mv`） | 2、3.16 |
| `MosaicComposeStage` 成员 `drawFrameCount`、`dropFrameCount`、`repeatFrameCount`（方法叫 `getDrawnFrameCount`、`getDroppedFrameCount`、`getRepeatFrameCount`） | 成员和方法用同一个词：`drawnFrameCount`、`droppedFrameCount`、`repeatedFrameCount`，方法 `getRepeatedFrameCount` | 3.6、3.1 |
| `MosaicComposeStage` 成员 `isChannelEnd`、`composeMosaicCount`，方法 `getComposeMosaicCount` | `isChannelEnded`、`composedMosaicCount`、`getComposedMosaicCount` | 3.1、3.4 |
| `composeNextMosaic` 局部变量 `hasDrawAnyCell` | `hasDrawnAnyCell` | 3.4 |
| `MosaicComposeStage::open` 参数 `reqColumnCount`、`reqRowCount` | `requestedColumnCount`、`requestedRowCount` | 2（参数叫 `requestedXxx`）、3.8（`req` 不在白名单） |
| `m5_mosaic_by_clock.cpp` 的 `openAlignedChannels`、`runAlignedComposeEncodeLoop` | `openChannelsWithTimestamps`、`runComposeByClockEncodeLoop` | 3.14、3.13 |
| `MasterClock::sleepUtilPositionUs` | `sleepUntilPositionUs` | 3.17（拼写；自测 `m5_self_test.cpp` 里本来就写的 `Until`） |

### 6.1.1 2026-12-09 补注释第 1 阶段（`common/`、`source/`、`decoder/`、`encoder/`、`rga/`、`sink/`）已改

用户授权改模糊的名字，交叉编译 0 警告（只补注释和改名，没上板）。

| 原来 | 改成 | 违反哪条 |
|---|---|---|
| `MppDecoder::init(codingType, requestLogName)` | `MppDecoder::open(codingType, requestedLogName)` | 3.12（`open` 表示拿到要配对释放的编解码器）、2（参数叫 `requestedXxx`） |
| `MppDecoder::feed(data, sizeBytes, isEos)`，`enum FeedResult { Sent, … }` | `putPacket(packetData, packetSizeBytes, isEos)`，`enum PutPacketResult { Accepted, Full, Error }` | 3.12（和 `decode_put_packet` 对应）；`Sent` 说不清"解码器收下了" |
| `MppDecoder::getFrame(outputFramePtr)`，`enum GetFrameResult { Frame, None, … }` | `takeFrame(decodedFramePtr)`，`enum TakeFrameResult { GotFrame, NoFrameYet, Error }` | 3.12（`get` 不能有副作用，取走帧是副作用）、3.15 |
| `MppDecoder::handleInfoChange` | `prepareBufferGroupForInfoChange` | 3.5（不用 `handle`） |
| `MppEncoder::init(reqConfig)` | `MppEncoder::open(requestedConfig)` | 3.12、2 |
| `MppEncoder::getHeader(header)` | `takeStreamHeader(streamHeader)` | 3.12（`MPP_ENC_GET_HDR_SYNC` 会记下"头已被取走"，有副作用） |
| `MppEncoder::encode` 的参数 `packet`，局部变量 `frame`、`f`、`encodePacket`、`length`、`bpsMin` | `encodedPacket`、`rawFrame`、`rawPacket`、`packetLengthBytes`、`minBps` | 3.1、3.10 |
| `MppEncoder` 没用到的成员 `logName`，多余的 `#include "decoder/mpp_decoder.h"` | 删掉 | — |
| `rga_compositor.cpp` 的 `wrapNv12Picture`、`toImRect`、`isCompressOk` | `makeRgaBuffer`、`makeImRect`、`isResizeOk` | 3.12（只算不申请用 `make`）、3.6（做的是缩放，不是压缩） |
| `nv12_picture.cpp` 的 `frameFmt`、`pixFmt` | `frameFormat`、`pixelFormat` | 3.8（`fmt` 不在白名单） |
| `stream_file_reader.cpp` 的 `readSizeBytes` | `chunkReadBytes` | 3.1 |

文件名 `rga_compositor` 没改（"合成器"说得通，m1、m2流程.md 大量引用）。

### 6.1.2 2026-12-09 补注释第 2 阶段（`pipeline/`、`sync/`）已改

交叉编译 0 警告，没上板。

| 原来 | 改成 | 违反哪条 |
|---|---|---|
| `DecodeStage::readNextFrame(frame)`，`enum ReadFrameResult` | `decodeNextFrame(decodedFramePtr)`，`enum DecodeFrameResult` | 3.12（`read` 只表示读文件、流的字节，这个函数还解码）、3.11 |
| `DecodeStage::open` 的参数 `_logName` | `requestedLogName` | 2 |
| `DecodeStage::getInputBytes`、`EncodeStage::getOutputBytes` | `getReadBytes`、`getWrittenBytes` | 3.15（和数据来源 `StreamFileReader::getReadBytes`、`StreamFileWriter::getWrittenBytes` 同词） |
| `setPtsFrameRate(framePerSecond)`（DecodeStage、DecodeChannel） | 参数 `fps` | 3.8（`fps` 在白名单） |
| `DecodeChannel` 构造参数 `queueCapacity` | `requestedQueueCapacityFrameCount` | 2、3.3 |
| `DecodeChannel::setDecodeStatus(reqIsDecodeOk)`，成员 `isDecodeOk` | 删掉 setter（只有 `runDecodeLoop` 自己用），成员改 `isDecodeLoopEndedOk`；对外的 `isDecodeLoopOk()` 不变 | 3.8（`req`）、3.5 |
| `FrameQueue::tryPopIfDue(nowUs, …)` | `tryPopIfDue(clockPositionUs, …)` | 3.15 |
| `composeNextMosaic` 的 `decodeChannel`（其实是 unique_ptr）、`mppFramePtr`、`decodePicture`；`composeMosaicByClock` 的 `decodeNv12Picture`；`open` 的 `rawGroup` | `channelPtr`、`decodedFramePtr`、`decodedPicture`、`decodedPicture`、`rawMosaicGroup` | 3.11、3.15、3.1 |
| `DecodeStage` 的 `outputFramePtr`、`frameResult`、`feedResult` | `takenFramePtr`、`takeFrameResult`、`putPacketResult` | 3.6（和第 1 阶段的 `takeFrame`、`putPacket` 同词） |
| `EncodeStage::drainEncoder` 的循环变量 `i`、`open` 的 `header` | `drainTryIndex`、`streamHeader` | 3.9 |
| `MasterClock::getMonotonicNowUs` 的局部变量 `now` | `monotonicTime` | 3.10 |

### 6.1.3 2026-12-09 补注释第 3 阶段（`app/`、`main.cpp`）已改

交叉编译 0 警告，没上板。原来 6.2 节"还没改"的两条在这里改完了。

| 原来 | 改成 | 违反哪条 |
|---|---|---|
| `struct AlignedChannelInput`，字段 `framePerSecond` | `TimedChannelInput`（比 `ChannelInput` 多了帧率和人为停顿），字段 `fps` | 3.14、3.8 |
| `runAlignedMosaicPipeline`、`runM5AlignedMosaic`、`runM5AlignedMosaicOnScreen` | `runMosaicByClockEncodePipeline`、`runM5MosaicByClock`、`runM5MosaicByClockToFifo` | 3.13（函数只写 FIFO，上屏是 gst 做的）、3.14 |
| `openAllChannel`、`abortAllChannel` | `openAllChannels`、`abortAllChannels`（m2流程.md 本来就是复数） | 3.17（拼写） |
| `printAllChannelResult`（打印并返回是否正常） | `checkAndPrintChannelResults` | 3.5（`print` 只打印、不返回信息） |
| m1 的 `runDecodeThread`、`ChannelDecodeResult::isDecodeOk`、`results`、`decodeStage`（unique_ptr）、循环变量 `i` | `decodeChannelToEnd`、`isDecodeEndedOk`、`channelResults`、`decodeStagePtr`、`channelIndex` | 3.12（`run` 只用于里程碑入口）、3.11、3.9 |
| m2 的 `runComposeLoop(…, writer)` | `runComposeSnapshotLoop(…, snapshotFileWriter)` | 3.5（还负责存图） |
| m3 的 `decodeChannel`、`decodeChannelRef` | `channelPtr`、`channel`（和 m2、m5 统一） | 3.6、3.11 |
| m5 的 `auto channelInput`（拷贝）、`auto mosaicPicture`（拷贝） | `const TimedChannelInput&`、`const Nv12Picture&` | — |
| m5_self_test 的 `makeFrameWithPts`、`frame`、`clock`、`framePtr`，说明文字里的 `nowUs` | `allocFrameWithPts`（申请了 MppFrame，要释放）、`rawFrame`、`masterClock`、`poppedFramePtr`、`clockPositionUs` | 3.12、3.15 |

注释改准的两处：`main.cpp` 写"不写时默认 m3"，代码默认是 m5；`m4_show_mosaic.cpp` 写"快放（推断，待上板）"，换成 2026-12-09 实测（60048 ms，按正常速度播）。

---|---|---|---|
| `app/app_config.h` | `struct AlignedChannelInput` | 说清它比 `ChannelInput` 多了什么，如 `TimedChannelInput`（多了帧率和人为停顿） | 3.14 |
| `app/m5_mosaic_by_clock.h` | `runAlignedMosaicPipeline`、`runM5AlignedMosaic`、`runM5AlignedMosaicOnScreen` | 去掉 `Aligned`，和文件名一致用 `ByClock`；`OnScreen` 那个按 3.13 说它自己做的事（写进 FIFO） | 3.13、3.14 |

---

## 7. Shell 脚本

### 7.1 变量后面紧跟中文时，写成 `${变量}`

2026-12-09 用户定。

```sh
echo "运行 $MILESTONE，输出到 FIFO"     # ❌ Mac 上打印成“运行 ��输出到 FIFO”
echo "运行 ${MILESTONE}，输出到 FIFO"   # ✅ 运行 m5screen，输出到 FIFO
```

**为什么**：shell 靠“下一个字符不能出现在变量名里”来判断变量名到哪结束。中文全角字符（`，`、`）`、`；`）在 UTF-8 里占 3 个字节，Mac 的 `/bin/sh` 会把其中一部分字节也算进变量名，去找一个不存在的变量，展开成空，剩下的半个字符就成了乱码。花括号把变量名的边界写死，就不用 shell 去猜。

2026-12-09 实测：`run_m4_on_board_with_mac.sh` 第 72 行的 `$MILESTONE，`、`（$GST_SINK）` 打印成 `n0_nvr_mosaic ��输出经 FIFO 交给 gst 显示（��`；改成 `${MILESTONE}`、`${GST_SINK}` 后正常。

- 跑在板子上的那段脚本（`BOARD_SCRIPT` 里用 `\$` 转义的变量）也一样，写成 `\${APP_RET}；`。这次板子上的 shell 没出问题，但换一个 shell 就可能出错
- 变量后面是空格、ASCII 标点（`/`、`.`、`"`）时不会出错，可以不加；拿不准就加
- 检查办法：`LC_ALL=C grep -nE '\$[A-Za-z_]+[^ -~]' 脚本.sh`，查出来的就是变量后面紧跟非 ASCII 字符的地方

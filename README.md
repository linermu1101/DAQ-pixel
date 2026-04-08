# 像素探测器上位机（Wuxi DAQ Pixel）

本项目是用于像素探测器实验的上位机应用，负责通过以太网对下位机（FPGA/ASIC）进行配置控制，并接收数据流解析成图像进行展示与保存。项目采用 Qt 架构，支持在 Windows 环境下构建与运行。

## 背景与目标
- 面向像素探测器的实验与验证场景，提供“寄存器配置、数据采集、图像可视化、日志与存储”等一站式功能。
- 兼容通过 UDP/RBCP 的寄存器读写以及 TCP 的数据帧接收，遵循《像素探测器上位机需求说明.pdf》中的协议与流程。

## 原理与数据流
- 控制链路：通过 UDP 封装 RBCP（SiTcpRbcpLib2），向目标设备写入/读取寄存器，实现芯片复位、DAC配置、阵列状态机、Gate 等操作。
- 采集链路：通过 TCP 接收连续帧数据，解析后生成图像。
- 帧格式（PDF 2.2）：
  - 帧头 4 字节：`0x33 0xCC [ID] 0x69`
  - 像素区域：`128×576`，每像素 4 字节（两个 14-bit 通道）。当前显示采用 A 通道，扩展为 16-bit 灰度。
- 图像展示：两个图像窗口上下排列显示解析后的图像，满足实验对比和联动查看的需求。

## 项目结构
```
├── appcore.[h|cpp]             // 应用核心：协调网络、解析、显示与存储
├── mainprocess.[h|cpp|ui]      // 主界面与交互逻辑
├── Module/
│   ├── network/                // UDP/RBCP与TCP接收
│   │   ├── udpcontrol.[h|cpp]  // SiTcpRbcpLib2封装 + 原始UDP回退
│   │   ├── tcpreceiver.[h|cpp] // TCP服务端/客户端接收数据
│   │   ├── SiTcpRbcpLib2.*     // 第三方RBCP库
│   ├── dataprocessing/         // 数据到图像的解析与处理
│   │   ├── frameparser.[h|cpp] // 帧头查找与像素解码（PDF 2.2）
│   │   ├── imageprocessor.*    // 16-bit灰度图生成
│   ├── storage/                // 原始数据或图像保存
│   └── utils/
│       ├── logger.*            // 日志工具（可扩展）
│       ├── threadpool.*        // 线程池封装（异步任务队列）
├── configure.ini               // 配置文件（可由程序生成）
├── wuxi_DAQ_pixel.pro          // qmake 工程文件
├── 像素探测器上位机需求说明.pdf // 协议与需求说明
└── receive_fpga_image.m 1.py       // Matlab和python参考脚本
```

## 构建与运行
- 系统要求：Windows，Qt 5.15/Qt 6（建议安装 Qt Creator），MSVC 或 MinGW 工具链。
- 构建方式（示例）：
  - 使用 Qt Creator 打开 `wuxi_DAQ_pixel.pro`，选择合适的 Kit，构建并运行。
  - 或命令行：
    - `qmake wuxi_DAQ_pixel.pro`
    - `nmake`（MSVC）或 `mingw32-make`（MinGW）

## 程序使用说明
1. 启动程序后，在左侧“探测器控制”面板中输入设备 IP。
2. 点击“连接设备”：程序将以 TCP 客户端模式连接设备（先建立TCP连接，再使用UDP下发配置），并通过线程池（串行任务队列）异步下发初始配置，避免 UI 卡顿。
   - 下发流程：芯片复位 → 配置复位 → DAC写入 → DAC提交 → 阵列清零 → 设置 Gate。
3. 可点击“写入配置文件”生成或应用 `configure.ini`（默认生成在程序当前目录）。
4. 设置采集帧数（如10帧），系统在达到指定帧数后自动停止采集，避免连续不断采集导致的卡死现象。
5. 点击“采集”开始接收 TCP 数据，右侧图像区域将上下展示两幅图像（当前两幅均显示主通道图像）。
6. 状态栏与日志窗口会显示实时信息；可点击“清空日志”重置输出。
7. 点击“停止采集”停止接收；点击“断开设备”终止连接。

## 配置文件（configure.ini）
- 程序支持按 INI 文件顺序执行配置，便于与 Python/Matlab 脚本保持一致。
- 包含DAC_test功能检测配置，地址为0x00010016，用于控制DAC_test输出0x00~0xff范围的值。
- 主要分组示例：
```
[ChipReset]
addr=0x00000003
val=0x01
delay_ms=500

[ConfigReset]
addr=0x00000001
val=0x01
delay_ms=100

[DAC]
addr1=0x00010000
val1=0x82
...
addr14=0x0001000D
val14=0x2A
...
addr_dac_test=0x00010016
val_dac_test=0x6E
commit_addr=0x0001001F
commit_val=0x01
commit_delay_ms=100

[Array]
rows=128
cols=24
reset_addr=0x0002001F
reset_val=0x00
start_addr=0x0002001F
start_val=0x02
start_delay_ms=150
per_pixel_addr1=0x00020003
per_pixel_val1=0x00
...
commit_addr=0x0002001F
commit_val=0x03
end_addr=0x0002001F
end_val=0x00
end_delay_ms=50

[Gate]
addr=0x00000002
val=0x01
```
- 若 `configure.ini` 不存在，“写入配置文件”会生成一个默认模板。

## 数据解析与显示
- 帧解析：`FrameParser::tryParse` 搜索帧头 `33 CC ? 69`，校验完整长度后解码 `128×576` 像素；每像素 4 字节拆为 A/B 两个 14-bit 通道（当前显示 A 通道，左移 2 位扩展到 16-bit）。
- 图像生成：`ImageProcessor::toQImage` 生成 `QImage::Format_Grayscale16` 图像。
- 图像展示：主界面仅保留两个图像标签，上下排列显示解析结果。
- 日志优化：TCP接收时不再直接输出二进制数据，改为记录数据块大小并提供前16字节的十六进制预览，避免日志乱码。

## 异步任务队列（线程池）
- `Module/utils/threadpool.*` 封装 `QThreadPool`，提供 `enqueue(std::function<void()>)` 接口。
- 在连接设备时将配置流程入队串行执行，UI 更新通过 `QMetaObject::invokeMethod(..., Qt::QueuedConnection)` 回到主线程，避免无响应。

## 网络与端口
- 默认 UDP（RBCP）端口：`4660`；默认 TCP 端口：`24`。
- 可通过 `AppCore::configureNetwork(ip, udpPort, tcpPort)` 调整；RBCP 超时默认为 `500 ms`。

## 近期改进与优化

### 1. 日志限流系统
- **线程池日志限流功能**：新增了高效的日志限流和缓冲系统，通过 `ThreadPool::logMessage` 方法处理大量日志输出，避免UI线程卡顿
- **批量日志处理**：实现了日志批量收集和定时发送机制，默认每50ms处理一批，每批最多200条日志
- **重复日志合并**：自动检测并合并重复日志，减少日志冗余，提升系统效率
- **线程安全保证**：所有日志操作都经过线程安全设计，避免跨线程访问问题

### 2. 多线程与线程安全优化
- **跨线程操作修复**：解决了"QObject::killTimer: Timers cannot be stopped from another thread"错误，确保定时器操作在正确的线程中执行
- **线程池优化**：将线程池最大线程数从1增加到4，支持并行执行任务，提高处理效率
- **线程安全检查**：所有可能在多线程环境中执行的操作都添加了线程检查和安全转换机制
- **异常安全**：增强了异常捕获和资源清理，确保程序在出现异常时能够优雅恢复

### 3. 连接和采集流程优化
- **采集帧数限制**：用户可设置目标采集帧数（如10帧），系统在达到指定帧数后自动停止采集，避免连续不断采集导致的卡死现象
- **连接顺序优化**：修改了设备连接逻辑，先建立TCP连接，然后在采集时再使用UDP下发配置，使连接更加稳定可靠
- **UDP配置优化**：在执行runArrayConfigZero等大量日志输出操作时，自动调整日志限流参数，临时增加批次大小和处理速度

### 4. 数据显示和日志输出优化
- **参数显示方式**：vth1Dac、vth2Dac、ldacVth1、ldacVth2和vthTest等参数的显示统一为十进制格式，输入框占位符从"0xXX"改为"XX"，提升用户使用体验
- **TCP日志优化**：修复了日志输出乱码问题，移除了直接输出二进制数据的代码，改为以十六进制格式显示关键数据预览
- **状态显示优化**：使用statusBar代替部分日志输出，提升用户交互体验

### 5. 功能扩展
- **数字测试码型**：增加了0x00和0x08两个数字测试码型选项，丰富了测试功能
- **DAC_test配置**：添加了32'h00010016地址的DAC_test配置处理，用于功能检测
- **工作/调试模式**：实现了工作/调试模式按钮功能，按下代表工作模式时下发0x82，按下代表调试模式时下发0x81

### 6. UI和用户体验
- **界面优化**：移除了冗余按钮，简化了操作流程
- **参数写入逻辑**：确保界面上按钮代表的值和框内填入的值能够正确替代对应地址的默认配置值
- **响应性改进**：所有可能阻塞UI的操作都移至后台线程执行，确保界面始终保持响应状态

### 7. 多帧累积功能
- **帧选择功能**：实现了选择任意两帧进行对应像素位置累加的功能，用户可从已采集的帧中选择要累加的两帧
- **对应像素累加**：支持选中两帧的对应像素位置累加（第一帧的pixelA+第二帧的pixelA，第一帧的pixelB+第二帧的pixelB）
- **安全像素累积**：采用安全的像素级累积算法，避免溢出，超过最大值时自动设为65535
- **图像尺寸验证**：累积前自动检查图像尺寸一致性，不匹配时记录警告并跳过
- **错误处理机制**：完善的文件存在性检查、图像加载失败处理和详细错误日志记录
- **累积结果显示**：自动查找累积后的最大值，生成A/B通道累积结果图像，并分别显示对应的colorbar

### 8. 图像处理增强
- **图像对比度增强**：实现了基于MATLAB重构的对比度增强算法，可通过参数调整增强强度
- **图像统计分析**：支持计算图像的均值、标准差、最小值和最大值等统计信息
- **灰度图像优化**：针对14位像素数据进行特殊处理，保持与MATLAB代码一致的像素值范围
- **归一化处理**：实现了类似MATLAB mat2gray函数的归一化功能，支持16位灰度图像的高效处理

### 9. Colorbar显示一致性优化
- **统一尺寸常量**：在appcore.cpp和mainprocess.cpp中定义全局DEFAULT_COLORBAR_WIDTH和DEFAULT_COLORBAR_HEIGHT常量，统一替换所有功能中的局部常量定义
- **优化colorbar生成**：修改updateImageDisplay、onDualFrameUpdated、onViewFrameClicked、onAccumulateFramesClicked等关键函数，统一使用全局常量
- **保存加载逻辑修复**：更新appcore.cpp中handleFrameParsed函数，确保colorbar保存和加载使用相同尺寸(60×300)
- **增强用户体验**：为colorbar标签添加"像素值颜色映射(由暗到亮)"工具提示，提升可操作性
- **错误处理优化**：添加colorbar文件不存在或加载失败时的实时生成逻辑，提高系统稳定性
- **显示设置统一**：为所有colorbar标签设置setFixedSize固定大小和setScaledContents(false)，确保显示一致性

### 10. 像素值查看功能增强
- **实时像素值显示**：优化handleLabelPixelClick函数，支持从AppCore的m_processedFrames缓存中直接获取并显示像素原始值
- **帧ID跟踪机制**：新增m_currentDisplayFrameId成员变量，实时跟踪当前显示的帧ID，确保点击查看像素值时使用正确的帧数据
- **多通道数据支持**：实现A/B双通道像素值同时提取和显示功能，分别展示对应位置的原始像素值
- **索引转换优化**：采用与onAccumulateFramesClicked相同的索引转换方式(frameIndexA=2*frameNumber-1, frameIndexB=2*frameNumber)，确保数据获取的一致性
- **坐标验证与边界检查**：添加完善的坐标验证和边界检查逻辑，防止数组越界访问
- **错误处理增强**：实现多级错误处理机制，在无法从缓存获取数据时自动回退到原有的积分图像或originalImage方案
- **帧查看同步更新**：在onViewFrameClicked函数中添加m_currentDisplayFrameId更新逻辑，确保手动查看指定帧时也能正确跟踪帧ID
- **状态栏实时反馈**：点击像素时在状态栏和专用标签中实时显示坐标、帧ID和对应的A/B通道原始值

## 常见问题与建议
- 连接无响应：确认 IP、端口与防火墙设置；确保设备端口开启。
- 图像过暗或对比不足：可在解析阶段调整通道合成或缩放（例如 `(A+B)/2` 或不同位移）。
- INI 地址与值格式：统一使用 `0x` 十六进制，确保长度与协议一致。
- RBCP 错误：查看日志中 `BUSERROR` 或 `TIMEOUT`，适当增大超时或检查硬件连通性。

## 致谢与参考
- RBCP 库来自 Bee Beans Technologies（SiTcpRbcpLib2）。
- 数据格式与时序参见《像素探测器上位机需求说明.pdf》及 `receive_fpga_image.m`。
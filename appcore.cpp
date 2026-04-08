#include "appcore.h"

// include module headers - adjust paths if needed
#include "Module/network/udpcontrol.h"
#include "Module/network/tcpreceiver.h"
#include "Module/dataprocessing/frameparser.h"
#include "Module/dataprocessing/imageprocessor.h"
#include "Module/storage/storage.h"
#include "Module/config/configmanager.h"
#include "Module/utils/logger.h"
#include "Module/utils/threadpool.h"

#include <QDebug>
#include <QHostAddress>
#include <QThread>
#include <QSettings>
#include <QFile>
#include <QDir>
#include <QThreadPool>
#include <QStringList>
#include <QPainter>
#include <QFont>

// Placeholder addresses; replace with real map
static constexpr uint32_t VTH1_DAC_BASE = 0x00010001; // Vth1_dac<0-3> (实际寄存器地址从0x00010001开始)
static constexpr uint32_t VTH2_DAC_BASE = 0x00010005; // Vth2_dac<0-3> (实际寄存器地址从0x00010005开始)
static constexpr uint32_t VTH_TEST_ADDR = 0x00001200; // Vth_test
static constexpr uint32_t DIGI_TEST_ADDR = 0x00010017; // digital test pattern
static constexpr uint32_t LDAC_VTH1_ADDR = 0x00001400; // LDAC_Vth1
static constexpr uint32_t LDAC_VTH2_ADDR = 0x00001404; // LDAC_Vth2
static constexpr uint32_t POL_ADDR       = 0x00001500; // POL
static constexpr uint32_t CAL_EN_ADDR    = 0x00001600; // Cal Enable

/******************************************************************************
 *
 * @file       appcore.cpp
 * @brief      上位机应用核心逻辑与模块协调
 *
 * @author     linermu
 * @date       2025/10/28
 * @history
 *****************************************************************************/
AppCore::AppCore(QObject *parent)
    : QObject(parent)
{
    // construct modules (they take parent for QObject ownership)
    m_udp = new UdpControl(this);
    m_tcp = new TcpReceiver(this);
    m_parser = new FrameParser(this);
    m_processor = new ImageProcessor(this);
    m_storage = new Storage(this);
    // 使用ThreadPool单例，不再创建新实例
    m_threadPool = ThreadPool::instance();

    // 连接线程池的日志批量处理信号
    connect(m_threadPool, &ThreadPool::batchLogsReady, this, &AppCore::handleBatchLogs);

    // 配置线程池日志限流（针对runArrayConfigZero等大量日志）
    // 注意：确保只在主线程中设置这些属性
    if (thread() == QThread::currentThread()) {
        m_threadPool->setLogThrottleEnabled(true);
        m_threadPool->setLogThrottleRate(50);    // 每50ms处理一批
        m_threadPool->setLogBatchSize(200);      // 每批最多200条
    } else {
        // 如果在非主线程，通过invokeMethod切换到正确线程
        QMetaObject::invokeMethod(this, [this]() {
            m_threadPool->setLogThrottleEnabled(true);
            m_threadPool->setLogThrottleRate(50);
            m_threadPool->setLogBatchSize(200);
        }, Qt::QueuedConnection);
    }

    // 连接logMessage信号到Logger单例的log方法，指定具体的重载版本
    connect(this, &AppCore::logMessage, Logger::instance(), static_cast<void (Logger::*)(const QString&)>(&Logger::log));

    // 初始化时间
    m_lastFrameTime = QTime::currentTime();
    m_statStartTime = QTime::currentTime();

    // 仅在构造函数中初始化基本组件，数据接收连接在startAcquisition中建立，避免重复连接
    connect(m_parser, &FrameParser::frameParsed, this, &AppCore::handleFrameParsed, Qt::UniqueConnection);

    // 注意：colorbar数据现在在handleFrameParsed中直接生成并通过dualFrameReady信号传递，不再需要单独的colorbarDataUpdated信号连接

    // 不再需要连接processedImage信号，因为我们直接在handleFrameParsed中发射frameReady信号
    // 这简化了信号处理流程，避免了潜在的线程问题

    // basic logs
    connect(m_tcp, &TcpReceiver::log, this, [this](const QString &s){ emit logMessage(s); });
    connect(m_udp, &UdpControl::log, this, [this](const QString &s){ emit logMessage(s); });

    connect(m_udp, &UdpControl::rbcpResponse, this, [this](const QByteArray &resp){
        m_threadPool->logMessage(QString("RBCP resp: %1").arg(QString(resp.toHex(' '))));
    });
   // connect(m_parser, &FrameParser::log, this, [this](const QString &s){ emit logMessage(s); });
}

AppCore::~AppCore()
{
    //stopAcquisition();
    // 不再删除ThreadPool实例，单例由系统管理生命周期
}

void AppCore::configureNetwork(const QString &ip, quint16 udpPort, quint16 tcpPort)
{
    m_ip = ip;
    m_udpPort = udpPort;
    m_tcpPort = tcpPort;

    // configure UDP controller (RBCP)
    m_udp->configure(QHostAddress(m_ip), m_udpPort);
    m_udp->setTimeoutMs(500); // match Python example (~1s) with moderate default
    emit logMessage(QString("UDP configured %1:%2").arg(m_ip).arg(m_udpPort));

    // configure TCP receiver (server/client mode per setting)
    auto mode = m_useTcpClientMode ? TcpReceiver::ClientMode : TcpReceiver::ServerMode;
    m_tcp->configure(mode, QHostAddress(m_ip), m_tcpPort);
    emit logMessage(QString("TCP configured %1:%2 mode=%3").arg(m_ip).arg(m_tcpPort).arg(m_useTcpClientMode?"client":"server"));
}

void AppCore::setTcpClientMode(bool enable)
{
    m_useTcpClientMode = enable;
}

bool AppCore::startAcquisition()
{
    if (m_running) return true;
    // start tcp listening / connection
    bool ok = m_tcp->start();

    if (!ok) {
        emit logMessage(QString("Failed to start TCP on %1:%2").arg(m_ip).arg(m_tcpPort));
        return false;
    }

    // 新的采集开始前，先清空已存储的帧数据
    m_processedFrames.clear();
    emit logMessage("已清空旧的帧缓存，准备新的采集");

    // 重置帧率统计相关计数器
    m_frameCount = 0;
    m_totalProcessedFrames = 0; // 重置总处理帧数计数器
    m_currentFps = 0;
    m_statStartTime = QTime::currentTime();
    m_lastFrameTime = QTime::currentTime();
    emit logMessage("帧率统计计数器已重置");

    // 采集启动后，确保数据接收与解析链路唯一连接
    connect(m_tcp, &TcpReceiver::dataReady, this, [this](const QByteArray &chunk){
        // 直接传递数据给FrameParser，不再通过线程池
        // FrameParser内部已经使用互斥锁确保线程安全
        if (m_parser && m_running) {
            try {
                m_parser->appendData(chunk);
            } catch (const std::exception &e) {
                emit logMessage(QString("TCP数据处理异常: %1").arg(e.what()));
            }
        }
    }, Qt::UniqueConnection);
    // frameParsed信号在构造函数中已经连接，这里不再重复连接

    // 连接TCP断开信号，用于检测数据传输中断
    connect(m_tcp, &TcpReceiver::disconnected, this, [this](){
        emit logMessage("警告：TCP连接已断开！数据传输可能已中断。");
        emit logMessage(QString("当前已处理帧数: %1").arg(m_totalProcessedFrames));
    }, Qt::UniqueConnection);

    // 连接TCP的日志信号，捕获所有TCP相关信息
    connect(m_tcp, &TcpReceiver::log, this, &AppCore::logMessage, Qt::UniqueConnection);

    m_running = true;
    emit logMessage("Acquisition started");
    return true;
}

void AppCore::stopAcquisition()
{
    if (!m_running) return;

    // 首先设置m_running为false，防止新的帧被处理
    m_running = false;

    // 断开信号连接，防止在停止后仍然接收新数据
    disconnect(m_tcp, &TcpReceiver::dataReady, nullptr, nullptr);
    disconnect(m_tcp, &TcpReceiver::disconnected, nullptr, nullptr);
    disconnect(m_tcp, &TcpReceiver::log, nullptr, nullptr);

    // 停止TCP接收
    m_tcp->stop();

    // 不再清除已存储的帧数据，保留用于多帧累加功能
    // m_processedFrames.clear();

    // 重置帧计数器
    m_frameCount = 0;

    // 记录停止信息
    emit logMessage(QString("采集已停止，已断开所有数据连接，保留帧缓存 (共%1帧)").arg(m_processedFrames.size()));
}

bool AppCore::isRunning() const { return m_running; }

void AppCore::resetDevice()
{
    // example: write a reset bit via RBCP (address and data are placeholders)
    uint8_t d = 0x01;
    QByteArray payload(reinterpret_cast<char*>(&d), 1);
    bool ok = m_udp->sendRbcpWrite(0x00000001, payload);
    const uint32_t RSTB_CTRL_ADDR = 0x00000003;
    bool RSTBok = m_udp->sendRbcpWrite(RSTB_CTRL_ADDR, payload);
    emit logMessage(QString("Reset command %1").arg((ok & RSTBok) ? "sent" : "failed"));
}

bool AppCore::chipReset() {
    QByteArray payload(1, '\0');
    payload[0] = char(0x01);
    bool ok = m_udp && m_udp->sendRbcpWrite(0x00000003u, payload);
    emit logMessage(QString("RBCP WR 0x%1 <- 0x%2 [%3]")
                    .arg(QString::number(0x00000003u, 16).toUpper())
                    .arg(QString::number(uint8_t(payload[0]), 16).toUpper())
                    .arg(ok ? "OK" : "FAIL"));
    // Python: 复位后等待约0.5s并读取状态验证
    QThread::msleep(500);
    if (m_udp) m_udp->sendRbcpRead(0x00000003u, 1);
    return ok;
}

bool AppCore::configReset() {
    QByteArray payload(1, '\0');
    payload[0] = char(0x01);
    bool ok = m_udp && m_udp->sendRbcpWrite(0x00000001u, payload);
    emit logMessage(QString("RBCP WR 0x%1 <- 0x%2 [%3]")
                    .arg(QString::number(0x00000001u, 16).toUpper())
                    .arg(QString::number(uint8_t(payload[0]), 16).toUpper())
                    .arg(ok ? "OK" : "FAIL"));
    // Python: 配置复位后等待约0.1s并读取DAC/阵列状态
    QThread::msleep(100);
    if (m_udp) {
        m_udp->sendRbcpRead(0x00010000u, 1); // DAC state
        m_udp->sendRbcpRead(0x00020000u, 1); // Array state
    }
    return ok;
}

bool AppCore::writeDacDefaults() {
    if (!m_udp) return false;
    struct Pair { uint32_t addr; uint8_t val; };
    const Pair seq[] = {
        {0x00010000u, 0x82},
        {0x00010001u, 0x6E}, {0x00010002u, 0x6E}, {0x00010003u, 0x6E}, {0x00010004u, 0x6E},
        {0x00010005u, 0x6E}, {0x00010006u, 0x6E}, {0x00010007u, 0x6E}, {0x00010008u, 0x6E},
        {0x00010009u, 0x2A}, {0x0001000Au, 0x2A}, {0x0001000Bu, 0x2A}, {0x0001000Cu, 0x2A},
        {0x0001000Du, 0x54},
        {0x0001000Eu, 0x2A}, {0x0001000Fu, 0x2A}, {0x00010010u, 0x2A},
        {0x00010011u, 0x05},
        {0x00010012u, 0x2A},
        {0x00010013u, 0x14},
        {0x00010014u, 0x2A}, // 修正为与Python一致
        {0x00010015u, 0xFF},
        {0x00010016u, 0xFF},
        {0x00010017u, 0x08},
    };
    bool allOk = true;
    for (const auto &p : seq) {
        QByteArray payload(1, '\0');
        payload[0] = char(p.val);
        bool ok = m_udp->sendRbcpWrite(p.addr, payload);
        emit logMessage(QString("RBCP WR 0x%1 <- 0x%2 [%3]")
                        .arg(QString::number(p.addr, 16).toUpper())
                        .arg(QString::number(p.val, 16).toUpper())
                        .arg(ok ? "OK" : "FAIL"));
        allOk = allOk && ok;
    }
    return allOk;
}

bool AppCore::triggerDacCommit() {
    QByteArray payload(1, '\0');
    payload[0] = char(0x01);
    bool ok = m_udp && m_udp->sendRbcpWrite(0x0001001Fu, payload);
    emit logMessage(QString("RBCP WR 0x%1 <- 0x%2 [%3]")
                    .arg(QString::number(0x0001001Fu, 16).toUpper())
                    .arg(QString::number(uint8_t(payload[0]), 16).toUpper())
                    .arg(ok ? "OK" : "FAIL"));
    // Python: DAC配置后逐项读取验证（0x00010000 .. 0x00010017，示例读取前24项）
    if (m_udp) {
        for (uint32_t i = 0; i < 24; ++i) {
            m_udp->sendRbcpRead(0x00010000u + i, 1);
        }
    }
    return ok;
}

bool AppCore::runArrayConfigZero(uint8_t calEnable, uint8_t pol, uint8_t ldacVth1, uint8_t ldacVth2) {
    if (!m_udp) return false;
    auto write8 = [&](uint32_t addr, uint8_t v){
        QByteArray payload(1, '\0'); payload[0] = char(v);
        bool ok = m_udp->sendRbcpWrite(addr, payload);
        // emit logMessage(QString("RBCP WR 0x%1 <- 0x%2 [%3]")
        //                 .arg(QString::number(addr, 16).toUpper())
        //                 .arg(QString::number(v, 16).toUpper())
        //                 .arg(ok ? "OK" : "FAIL"));
        return ok;
    };
    bool ok = true;
    ok = ok && write8(0x0002001Fu, 0x00); // reset
    ok = ok && write8(0x0002001Fu, 0x02); // start config
    // Python: 阵列开始配置后等待约150ms
    QThread::msleep(150);
    for (int r = 0; r < 128; ++r) {
        for (int c = 0; c < 24; ++c) {
            ok = ok && write8(0x00020003u, calEnable);
            ok = ok && write8(0x00020004u, pol);
            ok = ok && write8(0x00020005u, ldacVth1);
            ok = ok && write8(0x00020006u, ldacVth2);
            ok = ok && write8(0x0002001Fu, 0x03); // commit per-pixel
            if (!ok) return false;
        }
    }
    ok = ok && write8(0x0002001Fu, 0x00); // end
    // Python: 阵列配置结束后等待约50ms
    QThread::msleep(50);
    return ok;
}

//此函数已废弃
bool AppCore::applyIniConfig(const QString &iniPath)
{
    if (!m_udp) { emit logMessage("applyIniConfig: UDP not ready"); return false; }

    // 使用ConfigManager加载INI配置
    ConfigManager configMgr;
    QList<ConfigItem> configItems;

    uint32_t arrResetAddr, arrStartAddr, perAddr1, perAddr2, perAddr3, perAddr4, commitAddr, endAddr, gateAddr;
    uint8_t arrResetVal, arrStartVal, perVal1, perVal2, perVal3, perVal4, commitVal, endVal, gateVal;
    int startDelay, rows, cols, endDelay;

    bool loaded = configMgr.loadIniConfig(iniPath, configItems,
                                        arrResetAddr, arrResetVal,
                                        arrStartAddr, arrStartVal,
                                        startDelay, rows, cols,
                                        perAddr1, perVal1,
                                        perAddr2, perVal2,
                                        perAddr3, perVal3,
                                        perAddr4, perVal4,
                                        commitAddr, commitVal,
                                        endAddr, endVal, endDelay,
                                        gateAddr, gateVal);

    if (!loaded) {
        emit logMessage(QString("Failed to load INI config: %1").arg(iniPath));
        return false;
    }

    // 配置项已通过ConfigManager加载完成

    // 将所有操作添加到线程池任务队列中
    m_threadPool->enqueue([this, configItems, arrResetAddr, arrResetVal, arrStartAddr, arrStartVal,
                          startDelay, rows, cols, perAddr1, perVal1, perAddr2, perVal2,
                          perAddr3, perVal3, perAddr4, perVal4, commitAddr, commitVal,
                          endAddr, endVal, endDelay, gateAddr, gateVal]() {

        // write8函数定义在任务内部
        auto write8 = [this](uint32_t addr, uint8_t v){
            QByteArray payload(1, '\0'); payload[0] = char(v);
            bool ok = m_udp->sendRbcpWrite(addr, payload);
            emit logMessage(QString("INI WR 0x%1 <- 0x%2 [%3]")
                            .arg(QString::number(addr, 16).toUpper())
                            .arg(QString::number(v, 16).toUpper())
                            .arg(ok ? "OK" : "FAIL"));
            return ok;
        };

        // 1. 执行基本配置项（ChipReset, ConfigReset, DAC等）
        for (const auto &item : configItems) {
            write8(item.addr, item.val);
            if (item.delayAfter > 0) {
                QThread::msleep(item.delayAfter);
            }
        }

        // 2. 执行数组配置
        write8(arrResetAddr, arrResetVal);
        write8(arrStartAddr, arrStartVal);
        QThread::msleep(startDelay);

        for (int r=0; r<rows; ++r) {
            for (int c=0; c<cols; ++c) {
                write8(perAddr1, perVal1);
                write8(perAddr2, perVal2);
                write8(perAddr3, perVal3);
                write8(perAddr4, perVal4);
                write8(commitAddr, commitVal);
            }
        }

        write8(endAddr, endVal);
        QThread::msleep(endDelay);

        // 3. 执行Gate配置
        write8(gateAddr, gateVal);

        // 4. 发出配置完成消息
        emit logMessage(QString("已按configure.ini顺序写入配置完成"));

        // 5. 发出配置完成信号，通知UI层
        QMetaObject::invokeMethod(this, [this]() {
            emit iniConfigApplied(true);
        }, Qt::QueuedConnection);
    });

    return true;
}

void AppCore::setGate(bool on) {
    if (!m_udp) return;
    QByteArray payload(1, '\0');
    payload[0] = char(on ? 0x01 : 0x00);
    bool ok = m_udp->sendRbcpWrite(0x00000002u, payload);
    emit logMessage(QString("RBCP WR 0x%1 <- 0x%2 [%3]")
                    .arg(QString::number(0x00000002u, 16).toUpper())
                    .arg(QString::number(uint8_t(payload[0]), 16).toUpper())
                    .arg(ok ? "OK" : "FAIL"));
}

// Removed stray anonymous block that caused compilation error

void AppCore::setVth1Dac(int ch, uint8_t val)
{
    uint32_t addr = VTH1_DAC_BASE + uint32_t(ch);
    bool ok = rbcpWrite(addr, val);
    emit logMessage(QString("Vth1_dac[%1]=0x%2 %3").arg(ch).arg(QString::number(val,16)).arg(ok?"ok":"failed"));
}

void AppCore::setVth2Dac(int ch, uint8_t val)
{
    uint32_t addr = VTH2_DAC_BASE + uint32_t(ch);
    bool ok = rbcpWrite(addr, val);
    emit logMessage(QString("Vth2_dac[%1]=0x%2 %3").arg(ch).arg(QString::number(val,16)).arg(ok?"ok":"failed"));
}

void AppCore::setVthTest(uint8_t val)
{
    QByteArray payload(reinterpret_cast<char*>(&val), 1);
    bool ok = m_udp->sendRbcpWrite(VTH_TEST_ADDR, payload);
    emit logMessage(QString("Vth_test=0x%1 %2").arg(QString::number(val,16)).arg(ok?"ok":"failed"));
}

void AppCore::setDigitalTestPattern(uint8_t val)
{
    QByteArray payload(reinterpret_cast<char*>(&val), 1);
    bool ok = m_udp->sendRbcpWrite(DIGI_TEST_ADDR, payload);
    emit logMessage(QString("DigitalTest=0x%1 %2").arg(QString::number(val,16)).arg(ok?"ok":"failed"));
}

void AppCore::setLdacVth1(uint8_t val)
{
    QByteArray payload(reinterpret_cast<char*>(&val), 1);
    bool ok = m_udp->sendRbcpWrite(LDAC_VTH1_ADDR, payload);
    emit logMessage(QString("LDAC_Vth1=%1 %2").arg(val).arg(ok?"ok":"failed"));
}

void AppCore::setLdacVth2(uint8_t val)
{
    QByteArray payload(reinterpret_cast<char*>(&val), 1);
    bool ok = m_udp->sendRbcpWrite(LDAC_VTH2_ADDR, payload);
    emit logMessage(QString("LDAC_Vth2=%1 %2").arg(val).arg(ok?"ok":"failed"));
}

void AppCore::setPol(uint8_t val)
{
    QByteArray payload(reinterpret_cast<char*>(&val), 1);
    bool ok = m_udp->sendRbcpWrite(POL_ADDR, payload);
    emit logMessage(QString("POL=%1 %2").arg(val).arg(ok?"ok":"failed"));
}

void AppCore::setCalEnable(bool on)
{
    uint8_t v = on ? 1 : 0;
    QByteArray payload(reinterpret_cast<char*>(&v), 1);
    bool ok = m_udp->sendRbcpWrite(CAL_EN_ADDR, payload);
    emit logMessage(QString("CalEnable=%1 %2").arg(on?"ON":"OFF").arg(ok?"ok":"failed"));
}

bool AppCore::rbcpWrite(uint32_t addr, uint8_t value)
{
    if (!m_udp) return false;

    QByteArray payload(1, char(value));
    bool ok = m_udp->sendRbcpWrite(addr, payload);

    // 使用线程池的日志限流功能，避免大量RBCP写入日志导致卡顿
    // 确保线程安全：先创建消息字符串，再调用线程池方法
    const QString logMsg = QString("RBCP WR 0x%1 <- 0x%2 [%3]")
                     .arg(QString::number(addr, 16).toUpper())
                     .arg(QString::number(value, 16).toUpper())
                     .arg(ok ? "OK" : "FAIL");

    m_threadPool->logMessage(logMsg);

    return ok;
}

// 处理批量日志
void AppCore::handleBatchLogs(const QStringList &logs)
{
    // 确保在正确的线程中处理日志
    if (thread() != QThread::currentThread()) {
        // 如果不在同一个线程，通过invokeMethod切换到正确的线程
        QMetaObject::invokeMethod(this, "handleBatchLogs", Qt::QueuedConnection, Q_ARG(QStringList, logs));
        return;
    }

    // 将批量日志逐一发送到UI线程
    // 注意：这里emit的logMessage信号需要确保连接到UI线程的槽函数
    for (const QString &log : logs) {
        emit logMessage(log);
    }
}

// 设置工作/调试模式
bool AppCore::setWorkDebugMode(bool isWorkMode)
{
    if (!m_udp) return false;

    uint8_t modeValue = isWorkMode ? 0x82 : 0x81; // 工作模式: 0x82, 调试模式: 0x81
    QByteArray payload(1, char(modeValue));
    bool ok = m_udp->sendRbcpWrite(0x00010000, payload);

    emit logMessage(QString("RBCP WR 0x%1 <- 0x%2 [%3]")
                   .arg(QString::number(0x00010000, 16).toUpper())
                   .arg(QString::number(modeValue, 16).toUpper())
                   .arg(ok ? "OK" : "FAIL"));

    return ok;
}

void AppCore::writeAllConfig()
{
    // example default write (kept for backward compatibility)
    for (int ch = 0; ch < 4; ++ch) {
        uint8_t v = 0x6e;
        QByteArray payload(reinterpret_cast<char*>(&v), 1);
        m_udp->sendRbcpWrite(VTH1_DAC_BASE + ch, payload);
    }
    emit logMessage("Wrote basic configuration to device (example)");
}

void AppCore::setTargetFrameRate(int fps)
{
    if (fps > 0) {
        m_targetFrameRate = fps;
        m_frameInterval = 1000 / fps; // 计算帧间隔（毫秒）
        emit logMessage(QString("设置目标帧率: %1 fps (间隔: %2 ms)").arg(fps).arg(m_frameInterval));
    }
}

int AppCore::getCurrentFrameRate() const
{
    return m_currentFps;
}

int AppCore::getTotalProcessedFrames() const
{
    return m_totalProcessedFrames;
}

void AppCore::setTargetFrameCount(int count)
{
    m_targetFrameCount = count;
    emit logMessage(QString("设置目标采集帧数: %1").arg(count));
}

int AppCore::getTargetFrameCount() const
{
    return m_targetFrameCount;
}

// 帧验证和异常检测的辅助结构
struct AbnormalInfo {
    QVector<int> columns;
    QVector<uint16_t> actualValues;
    QVector<uint16_t> expectedValues;
};

QImage AppCore::generateColorbar(int width, int height, const QVector<int> &ticks, const QStringList &tickLabels)
{
    QImage colorbar(width, height, QImage::Format_RGB32);
    colorbar.fill(Qt::white);

    // 绘制色带（纵向）
    const int colorBandWidth = width - 50; // 留出空间显示刻度标签
    for (int y = 0; y < height; ++y) {
        // 反向计算value，使0在底部，1在顶部
        double value = 1.0 - static_cast<double>(y) / (height - 1);
        QRgb color;

        // Jet色图实现：严格按照蓝→青→黄→红的渐变，与MATLAB/OpenCV完全一致
        double r, g, b;
        if (value < 0.25) {
            // 蓝→青: (0,0,1) → (0,1,1)
            r = 0.0;
            g = 4.0 * value;
            b = 1.0;
        } else if (value < 0.5) {
            // 青→黄: (0,1,1) → (1,1,0)
            r = 4.0 * (value - 0.25);
            g = 1.0;
            b = 1.0 - 4.0 * (value - 0.25);
        } else if (value < 0.75) {
            // 黄→橙: (1,1,0) → (1,0.5,0)
            r = 1.0;
            g = 1.0 - 4.0 * (value - 0.5);
            b = 0.0;
        } else {
            // 橙→红: (1,0.5,0) → (1,0,0)
            r = 1.0;
            g = 0.5 - 2.0 * (value - 0.75);
            b = 0.0;
        }
        color = qRgb(static_cast<int>(r * 255), static_cast<int>(g * 255), static_cast<int>(b * 255));

        // 填充垂直线
        for (int x = 0; x < colorBandWidth; ++x) {
            colorbar.setPixel(x, y, color);
        }
    }

    // 绘制刻度和标签
    QPainter painter(&colorbar);
    painter.setPen(Qt::black);
    QFont font = painter.font();
    font.setPointSize(8);
    painter.setFont(font);
    painter.drawLine(colorBandWidth, 0, colorBandWidth, height - 1); // 右侧线

    // 默认刻度（如果没有提供）
    QVector<int> finalTicks = ticks;
    QStringList finalLabels = tickLabels;
    if (ticks.isEmpty()) {
        // 使用实际计数值作为刻度，而不是百分比
        finalTicks.resize(5);
        finalTicks[0] = 0;
        finalTicks[1] = 4096;
        finalTicks[2] = 8192;
        finalTicks[3] = 12288;
        finalTicks[4] = 16383;

        // 标签与计数值相同
        finalLabels.clear();
        for (int tick : finalTicks) {
            finalLabels.append(QString::number(tick));
        }
    }

    // 绘制刻度和标签（纵向）
    // 首先计算数据范围，用于将计数值映射到colorbar位置
    int dataMin = finalTicks.first();
    int dataMax = finalTicks.last();
    double dataRange = dataMax - dataMin;

    for (int i = 0; i < finalTicks.size(); ++i) {
        int y;

        // 处理数据范围为0的情况（所有值相同）
        if (dataRange == 0) {
            // 将所有刻度放在中间位置
            y = height / 2;
        } else {
            // 将计数值映射到colorbar位置（0%对应底部，100%对应顶部）
            double normalizedValue = (finalTicks[i] - dataMin) / dataRange;
            y = static_cast<int>(height - 1 - (normalizedValue * (height - 1)));
        }

        painter.drawLine(colorBandWidth - 5, y, colorBandWidth + 5, y);

        if (i < finalLabels.size()) {
            // 调整文本矩形，确保标签不会在顶部或底部被截断
            int textY = y;
            // 对于底部标签（最小值），确保不超出底部边界
            if (i == 0) { // 第一个标签（最小值，显示在底部）
                textY = height - 8;
            }
            // 对于顶部标签（最大值），确保不超出顶部边界
            else if (i == finalLabels.size() - 1) { // 最后一个标签（最大值，显示在顶部）
                textY = 8;
            }

            // 增加宽度确保5位数标签完全可见，并调整高度为16像素
            QRect textRect(colorBandWidth + 5, textY - 8, 55, 16);
            painter.drawText(textRect, Qt::AlignVCenter, finalLabels[i]);
        }
    }

    return colorbar;
}

void AppCore::handleFrameParsed(QSharedPointer<Frame> frame)
{
    // 首先检查是否正在运行，如果停止采集则立即返回
    if (!m_processor || !frame || !m_running) {
        emit logMessage("警告: 收到帧但采集已停止，忽略处理");
        return;
    }

    // 获取当前时间
    QTime currentTime = QTime::currentTime();

    // 帧率统计 - 在主线程中执行
    m_frameCount++;
    m_totalProcessedFrames++; // 增加总处理帧数计数器（不重置）
    int statElapsed = m_statStartTime.msecsTo(currentTime);

    // 每5秒更新一次帧率统计
    if (statElapsed >= 5000) {
        m_currentFps = static_cast<int>((m_frameCount * 1000.0) / statElapsed);
        emit logMessage(QString("实际帧率: %1 fps (5秒内处理了%2帧，累计处理%3帧)").arg(m_currentFps).arg(m_frameCount).arg(m_totalProcessedFrames));
        // 重置短期统计，但保留总计数
        m_statStartTime = currentTime;
        m_frameCount = 0;
    }

    // 处理并转发所有帧，不再丢弃任何帧
    m_lastFrameTime = currentTime;

    // 再次检查m_running状态，确保在处理前状态仍然有效
    if (!m_running) {
        emit logMessage("警告: 处理过程中采集状态改变，忽略帧处理");
        return;
    }

    try {
        // 与MATLAB重构代码保持一致的参数定义
        const int width = 288;
        const int height = 256;
        const int totalPixels = width * height;
        const uint16_t fixedExpectedVal = 0x1388; // 5000，对应MATLAB中的fixedExpectedVal
        //const uint16_t maxPixelVal = 16383;        // 14位最大值

        // 使用双通道处理
        QImage channelA, channelB;
        m_processor->processDualChannelData(frame->pixelData, width, height, channelA, channelB);

        // 帧验证：计算有效占比和数据范围，与MATLAB代码validateFrame函数对应
        int validCountA = 0, validCountB = 0;
        QVector<bool> isAbnormalA(height, false);
        QVector<bool> isAbnormalB(height, false);
        QVector<AbnormalInfo> abnormalInfoA(height);
        QVector<AbnormalInfo> abnormalInfoB(height);

        // 计算数据的最大最小值
        uint16_t maxPixelValA = 0;
        uint16_t maxPixelValB = 0;
        uint16_t minPixelValA = 0xFFFF;
        uint16_t minPixelValB = 0xFFFF;

        // 计算有效占比并检测异常像素
        for (int row = 0; row < height; ++row) {
            AbnormalInfo infoA, infoB;

            for (int col = 0; col < width; ++col) {
                // 计算原始数据索引（交错存储）
                int pixelIndex = row * width + col;
                int baseIndex = pixelIndex * 2;

                if (baseIndex + 1 < frame->pixelData.size()) {
                    uint16_t pixelA = frame->pixelData[baseIndex] & 0x3FFF;
                    uint16_t pixelB = frame->pixelData[baseIndex + 1] & 0x3FFF;

                    // 更新最大最小值
                    maxPixelValA = qMax(maxPixelValA, pixelA);
                    maxPixelValB = qMax(maxPixelValB, pixelB);
                    minPixelValA = qMin(minPixelValA, pixelA);
                    minPixelValB = qMin(minPixelValB, pixelB);

                    // 检查像素是否有效
                    if (pixelA == fixedExpectedVal) {
                        validCountA++;
                    } else {
                        infoA.columns.push_back(col);
                        infoA.actualValues.push_back(pixelA);
                        infoA.expectedValues.push_back(fixedExpectedVal);
                    }

                    if (pixelB == fixedExpectedVal) {
                        validCountB++;
                    } else {
                        infoB.columns.push_back(col);
                        infoB.actualValues.push_back(pixelB);
                        infoB.expectedValues.push_back(fixedExpectedVal);
                    }
                }
            }

            // 记录异常行信息
            if (!infoA.columns.empty()) {
                isAbnormalA[row] = true;
                abnormalInfoA[row] = infoA;
            }

            if (!infoB.columns.empty()) {
                isAbnormalB[row] = true;
                abnormalInfoB[row] = infoB;
            }
        }

        // 计算有效占比
        double validRatioA = static_cast<double>(validCountA) / totalPixels;
        double validRatioB = static_cast<double>(validCountB) / totalPixels;


        // 存储处理过的帧，用于后续读取指定帧
        m_processedFrames.append(frame);

        // 限制存储的帧数，避免内存溢出（保留最近1000帧）
        if (m_processedFrames.size() > 1000) {
            m_processedFrames.removeFirst();
        }

        // 直接发射双通道图像就绪信号，让UI更新
        // 传递帧ID和有效占比信息，以及数据的最大最小值，同时传递colorbar数据
        uint16_t maxPixelVal = qMax(maxPixelValA, maxPixelValB);
        uint16_t minPixelVal = qMin(minPixelValA, minPixelValB);

        // 生成colorbar数据
        QVector<uint16_t> ticksA, ticksB;
        QStringList labelsA, labelsB;

        // 为通道A生成5个均匀分布的colorbar刻度和标签
        const int numTicks = 5;
        ticksA.resize(numTicks);
        labelsA.clear();

        // 线性插值计算5个均匀分布的刻度值
        for (int i = 0; i < numTicks; ++i) {
            double tickValue = minPixelVal + i * (maxPixelVal - minPixelVal) / (numTicks - 1);
            tickValue = qRound(tickValue); // 四舍五入到整数
            ticksA[i] = static_cast<uint16_t>(tickValue);
            labelsA.append(QString::number(static_cast<int>(tickValue)));
        }

        // 为通道B生成相同的刻度和标签
        ticksB = ticksA;
        labelsB = labelsA;

        emit dualFrameReady(channelA, channelB, m_totalProcessedFrames, validRatioA, validRatioB, fixedExpectedVal, maxPixelVal, minPixelVal, ticksA, labelsA, ticksB, labelsB);
        //qDebug() << "maxPixelVal: "<< maxPixelVal<<"minPixelVal: "<< minPixelVal ;

        // 为了兼容旧的单通道处理，仍然发射frameReady信号，使用通道A的数据
        // 同时传递帧ID和有效占比信息
        //emit frameReady(channelA, m_totalProcessedFrames, validRatioA, fixedExpectedVal);

        // 再次检查运行状态
        if (!m_running) {
            emit logMessage("警告: 处理完成前采集已停止，跳过数据保存");
            return;
        }

        // 生成colorbar的函数，与mainprocess.cpp中的实现完全一致


    // 直接执行数据保存
    if (m_storage && m_running) {
        try {
            // 保存原始数据
            QByteArray raw(reinterpret_cast<const char*>(frame->pixelData.constData()),
                           frame->pixelData.size() * sizeof(uint16_t));
            m_storage->saveRaw(raw, QStringLiteral("D:/data/raw"));

            // 保存两个通道的图像为Tiff格式
            QDir imageDir(QStringLiteral("D:/data/images"));
            if (!imageDir.exists()) {
                imageDir.mkpath(".");
            }

            QString tiffPathA = QStringLiteral("D:/data/images/frame_%1_A.tiff").arg(m_totalProcessedFrames, 6, 10, QLatin1Char('0'));
            QString tiffPathB = QStringLiteral("D:/data/images/frame_%1_B.tiff").arg(m_totalProcessedFrames, 6, 10, QLatin1Char('0'));

            // 生成并保存colorbar，使用与mainprocess.cpp统一的尺寸
            const int DEFAULT_COLORBAR_WIDTH = 60;
            const int DEFAULT_COLORBAR_HEIGHT = 300;

            // 转换uint16_t类型的ticks为int类型
            QVector<int> ticksAInt;
            for (const auto &tick : ticksA) {
                ticksAInt.append(static_cast<int>(tick));
            }

            // 使用handleFrameParsed中生成的ticksA和labelsA
            QImage colorbarA = generateColorbar(DEFAULT_COLORBAR_WIDTH, DEFAULT_COLORBAR_HEIGHT, ticksAInt, labelsA);

            // 转换uint16_t类型的ticks为int类型
            QVector<int> ticksBInt;
            for (const auto &tick : ticksB) {
                ticksBInt.append(static_cast<int>(tick));
            }

            // 使用handleFrameParsed中生成的ticksB和labelsB
            QImage colorbarB = generateColorbar(DEFAULT_COLORBAR_WIDTH, DEFAULT_COLORBAR_HEIGHT, ticksBInt, labelsB);

            QString colorbarPathA = QStringLiteral("D:/data/images/frame_%1_A_colorbar.tiff").arg(m_totalProcessedFrames, 6, 10, QLatin1Char('0'));
            QString colorbarPathB = QStringLiteral("D:/data/images/frame_%1_B_colorbar.tiff").arg(m_totalProcessedFrames, 6, 10, QLatin1Char('0'));

            // 保存图像和colorbar
            m_storage->saveTiff(channelA, tiffPathA);
            m_storage->saveTiff(channelB, tiffPathB);
            m_storage->saveTiff(colorbarA, colorbarPathA);
            m_storage->saveTiff(colorbarB, colorbarPathB);

            emit logMessage(QString("已保存帧 #%1 的图像和colorbar").arg(m_totalProcessedFrames));
        } catch (const std::exception &e) {
            emit logMessage(QString("保存数据时发生异常: %1").arg(e.what()));
        } catch (...) {
            emit logMessage("保存数据时发生未知异常");
        }
    }

        // 保存处理过的帧到m_processedFrames，用于多帧累加功能
        m_processedFrames.append(frame);
        emit logMessage(QString("已处理帧 #%1，像素数: %2，已保存到缓存 (共%3帧)").arg(m_totalProcessedFrames).arg(frame->pixelData.size()).arg(m_processedFrames.size()));

        // 再次检查是否还在运行状态
        if (!m_running) {
            return;
        }

        // 检查是否达到目标帧数
        if (m_targetFrameCount > 0 && m_totalProcessedFrames >= m_targetFrameCount) {
            emit logMessage(QString("达到目标帧数 %1，停止采集").arg(m_targetFrameCount));
            stopAcquisition();
            emit acquisitionCompleted(m_totalProcessedFrames);
        }
    } catch (const std::exception &e) {
        // 捕获并记录可能的异常
        emit logMessage(QString("处理帧时发生异常: %1").arg(e.what()));
    } catch (...) {
        emit logMessage("处理帧时发生未知异常");
    }

    // 确保即使发生异常，也不会在后续处理中使用无效数据
        if (!m_running) {
            return;
        }
    }

//这个函数好像没用上
bool AppCore::readAndDisplaySpecificFrame(int frameIndex)
{
    // 参数有效性检查
    if (frameIndex < 0 || frameIndex >= m_processedFrames.size()) {
        emit logMessage(QString("错误: 无效的帧索引 %1，总帧数: %2").arg(frameIndex).arg(m_processedFrames.size()));
        return false;
    }

    try {
        // 获取指定的帧
        QSharedPointer<Frame> frame = m_processedFrames[frameIndex];

        // 使用双通道处理来显示帧
        const int width = 288;
        const int height = 256;
        QImage channelA, channelB;

        // 处理帧数据
        if (m_processor) {
            m_processor->processDualChannelData(frame->pixelData, width, height, channelA, channelB);

            // 发射信号更新UI显示，传递帧ID和有效占比信息
            // 对于特定帧的查询，需要重新计算有效占比
            int validCountA = 0, validCountB = 0;
            const int totalPixels = width * height;
            const uint16_t fixedExpectedVal = 0x1388;

            for (int row = 0; row < height; ++row) {
                for (int col = 0; col < width; ++col) {
                    // 计算原始数据索引（交错存储）
                    int pixelIndex = row * width + col;
                    int baseIndex = pixelIndex * 2;

                    if (baseIndex + 1 < frame->pixelData.size()) {
                        uint16_t pixelA = frame->pixelData[baseIndex] & 0x3FFF;
                        uint16_t pixelB = frame->pixelData[baseIndex + 1] & 0x3FFF;

                        if (pixelA == fixedExpectedVal) {
                            validCountA++;
                        }
                        if (pixelB == fixedExpectedVal) {
                            validCountB++;
                        }
                    }
                }
            }

            double validRatioA = static_cast<double>(validCountA) / totalPixels;
            double validRatioB = static_cast<double>(validCountB) / totalPixels;

            // 计算数据的最大最小值
            uint16_t maxPixelValA = 0;
            uint16_t maxPixelValB = 0;
            uint16_t minPixelValA = 0xFFFF;
            uint16_t minPixelValB = 0xFFFF;

            // 计算实际的像素值范围
            for (int row = 0; row < height; ++row) {
                for (int col = 0; col < width; ++col) {
                    // 计算原始数据索引（交错存储）
                    int pixelIndex = row * width + col;
                    int baseIndex = pixelIndex * 2;

                    if (baseIndex + 1 < frame->pixelData.size()) {
                        uint16_t pixelA = frame->pixelData[baseIndex] & 0x3FFF;
                        uint16_t pixelB = frame->pixelData[baseIndex + 1] & 0x3FFF;

                        // 更新最大最小值
                        maxPixelValA = qMax(maxPixelValA, pixelA);
                        maxPixelValB = qMax(maxPixelValB, pixelB);
                        minPixelValA = qMin(minPixelValA, pixelA);
                        minPixelValB = qMin(minPixelValB, pixelB);
                    }
                }
            }

            uint16_t maxPixelVal = qMax(maxPixelValA, maxPixelValB);
            uint16_t minPixelVal = qMin(minPixelValA, minPixelValB);

            // 生成colorbar数据，使用5个均匀分布的刻度
            QVector<uint16_t> ticksA, ticksB;
            QStringList labelsA, labelsB;

            // 为通道A生成5个均匀分布的colorbar刻度和标签
            const int numTicks = 5;
            ticksA.resize(numTicks);
            labelsA.clear();

            // 线性插值计算5个均匀分布的刻度值
            for (int i = 0; i < numTicks; ++i) {
                double tickValue = minPixelVal + i * (maxPixelVal - minPixelVal) / (numTicks - 1);
                tickValue = qRound(tickValue); // 四舍五入到整数
                ticksA[i] = static_cast<uint16_t>(tickValue);
                labelsA.append(QString::number(static_cast<int>(tickValue)));
            }

            // 为通道B生成相同的刻度和标签
            ticksB = ticksA;
            labelsB = labelsA;

            // 发射带有完整信息的信号，包括colorbar数据
            emit dualFrameReady(channelA, channelB, frame->frameId, validRatioA, validRatioB, fixedExpectedVal, maxPixelVal, minPixelVal, ticksA, labelsA, ticksB, labelsB);
            // 保持向后兼容，仍然发射frameReady信号
            emit frameReady(channelA, frame->frameId, validRatioA, fixedExpectedVal);

            emit logMessage(QString("已显示帧 #%1 (索引: %2)，ID: %3").arg(frameIndex + 1).arg(frameIndex).arg(frame->frameId));
            return true;
        } else {
            emit logMessage("错误: 图像处理模块未初始化");
            return false;
        }
    } catch (const std::exception &e) {
        emit logMessage(QString("显示指定帧时发生异常: %1").arg(e.what()));
        return false;
    } catch (...) {
        emit logMessage("显示指定帧时发生未知异常");
        return false;
    }
}

int AppCore::getProcessedFramesCount() const
{
    return m_processedFrames.size();
}

QSharedPointer<Frame> AppCore::getProcessedFrame(int index) const
{
    if (index >= 0 && index < m_processedFrames.size()) {
        return m_processedFrames[index];
    }
    return nullptr; // 索引无效返回空指针
}

void AppCore::clearProcessedFrames()
{
    m_processedFrames.clear();
    emit logMessage("已清除所有存储的帧数据");
}






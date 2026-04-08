#ifndef APPCORE_H
#define APPCORE_H

#include <QObject>
#include <QImage>
#include <QHostAddress>
#include "Module/dataprocessing/frameparser.h"
#include "Module/utils/threadpool.h"

class UdpControl;
class TcpReceiver;
class FrameParser;
class ImageProcessor;
class Storage;

class AppCore : public QObject
{
    Q_OBJECT
public:
    explicit AppCore(QObject *parent = nullptr);
    ~AppCore();

    // network/config
    void configureNetwork(const QString &ip, quint16 udpPort = 4660, quint16 tcpPort = 24);
    void setTcpClientMode(bool enable);

    // control
    bool startAcquisition();
    void stopAcquisition();
    bool isRunning() const;
    
    // 读取并显示指定帧
    bool readAndDisplaySpecificFrame(int frameIndex);
    
    // 获取已处理帧的数量
    int getProcessedFramesCount() const;
    
    // 获取指定索引的已处理帧
    QSharedPointer<Frame> getProcessedFrame(int index) const;
    
    // 清除所有已存储的帧
    void clearProcessedFrames();
    
    // 帧率控制
    void setTargetFrameRate(int fps);
    int getCurrentFrameRate() const; // 获取当前实际帧率
    int getTotalProcessedFrames() const; // 获取总处理帧数
    
    // 目标帧数设置和获取
    void setTargetFrameCount(int count);
    int getTargetFrameCount() const;

    // device control
    void resetDevice();
    void writeAllConfig();
    void setGate(bool on);
    void resetChip();

    // configuration sequences per Python order
    bool chipReset();              // 0x00000003 <- 0x01
    bool configReset();            // 0x00000001 <- 0x01
    bool writeDacDefaults();       // 0x00010000..0x00010017 per provided values
    bool triggerDacCommit();       // 0x0001001F <- 0x01
    bool runArrayConfigZero(uint8_t calEnable, uint8_t pol, uint8_t ldacVth1, uint8_t ldacVth2);     // 0x0002001F state machine + per-pixel zeros

    // config writes (public API used by UI buttons)
    void setVth1Dac(int ch, uint8_t val);
    void setVth2Dac(int ch, uint8_t val);
    void setVthTest(uint8_t val);
    void setDigitalTestPattern(uint8_t val);
    void setLdacVth1(uint8_t val);
    void setLdacVth2(uint8_t val);
    void setPol(uint8_t val);
    void setCalEnable(bool on);
    
    // 设置工作/调试模式
    bool setWorkDebugMode(bool isWorkMode);

    // apply configuration from INI (Python order)
    bool applyIniConfig(const QString &iniPath);
    
    // 直接RBCP写入（用于面板配置写入）
    bool rbcpWrite(uint32_t addr, uint8_t value);
    
    // Colorbar生成函数，与mainprocess.cpp中的实现完全一致
    QImage generateColorbar(int width, int height, const QVector<int> &ticks, const QStringList &tickLabels);
signals:
    void frameReady(const QImage &img, int frameId, double validRatio, uint16_t fixedExpectedVal);
    // 当双通道图像数据准备好时发出，包含colorbar数据
    void dualFrameReady(const QImage &channelA, const QImage &channelB, int frameId, double validRatioA, double validRatioB, uint16_t fixedExpectedVal, uint16_t maxPixelVal, uint16_t minPixelVal, const QVector<uint16_t> &ticksA, const QStringList &labelsA, const QVector<uint16_t> &ticksB, const QStringList &labelsB);
    void logMessage(const QString &msg);
    // 配置文件写入完成信号
    void iniConfigApplied(bool success);
    // 采集完成信号
    void acquisitionCompleted(int totalFrames);

private slots:
   // void handleTcpData(const QByteArray &chunk);
    void handleFrameParsed(QSharedPointer<Frame> frame);
    void handleBatchLogs(const QStringList &logs);

private:
    // modules (assumed located under module/...)
    UdpControl *m_udp = nullptr;
    TcpReceiver *m_tcp = nullptr;
    FrameParser *m_parser = nullptr;
    ImageProcessor *m_processor = nullptr;
    Storage *m_storage = nullptr;

    QString m_ip;
    quint16 m_udpPort = 4660;
    quint16 m_tcpPort = 24;

    bool m_running = false;
    bool m_useTcpClientMode = false;
    
    // 线程池，用于异步执行配置写入等操作
    ThreadPool *m_threadPool = nullptr;
    
    // 帧率控制相关成员
    int m_targetFrameRate = 2; // 默认目标帧率2fps，与下位机匹配
    int m_frameInterval = 500; // 默认帧间隔500ms
    QTime m_lastFrameTime;     // 上一帧处理时间
    int m_targetFrameCount = 0; // 目标采集帧数
    
    // 帧率统计相关
    QTime m_statStartTime;     // 统计开始时间
    int m_frameCount = 0;      // 短期帧数计数（用于帧率计算）
    int m_totalProcessedFrames = 0; // 总处理帧数（不重置）
    int m_currentFps = 0;      // 当前实际帧率
    
    // 存储处理过的帧，用于读取指定帧
    QVector<QSharedPointer<Frame>> m_processedFrames;
};

#endif // APPCORE_H

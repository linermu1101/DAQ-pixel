#pragma once


#include <QObject>
#include <QImage>
#include <QVector>
#include <QMutex>
#include <QStringList>

// Jet色图映射函数
QRgb jetColorMap(double value);


class ImageProcessor : public QObject {
    Q_OBJECT
public:
    explicit ImageProcessor(QObject *parent=nullptr);
    ~ImageProcessor();


    // convert raw pixel vector to QImage (example signature)
    QImage toQImage(const QVector<uint16_t> &pixels, int width, int height);
    
    // process dual channel pixel data
    void processDualChannelData(const QVector<uint16_t> &rawData, int width, int height, 
                               QImage &channelA, QImage &channelB);
    
    // 自适应刻度生成函数
    void getAdaptiveTicks(const QVector<uint16_t> &data, uint16_t maxFullScale, 
                         QVector<uint16_t> &ticks, QStringList &tickLabels);
    
    // 获取当前图像的数据范围
    void getCurrentDataRange(uint16_t &minValue, uint16_t &maxValue);
    
    // 获取当前的刻度和标签
    void getCurrentTicks(QVector<uint16_t> &ticks, QStringList &tickLabels);
    
    // 设置是否使用内部生成的刻度（false时表示由外部如MainProcess管理刻度）
    void setUseInternalTicks(bool useInternal);
    
    // 获取是否使用内部生成的刻度
    bool useInternalTicks() const;


private:
    QMutex m_mutex; // 用于保护共享资源的互斥锁
    
    // 保存当前图像的数据范围和刻度信息
    uint16_t m_currentMinValue; // 当前图像的最小像素值
    uint16_t m_currentMaxValue; // 当前图像的最大像素值
    QVector<uint16_t> m_currentTicks; // 当前的刻度值
    QStringList m_currentTickLabels; // 当前的刻度标签
    
    // 是否使用内部生成的刻度
    bool m_useInternalTicks;
    
    // 归一化图像（从像素数据转换）
    void normalizeImage(const QVector<uint16_t> &pixelData, QImage &image);
    
    // 归一化图像（直接处理QImage）
    void normalizeImage(QImage &image);
    QImage toQImage(const QByteArray &pixelData, int width, int height);

    QImage normalizeImage(const QImage &inputImage);
    void getAdaptiveTicks(QVector<uint16_t> &ticks, QStringList &labels);
    QRgb jetColorMap(double value);
signals:
    void processedImage(const QImage &img);
    
    // signal emitted when dual channel processing is complete
    void processedDualImage(const QImage &channelA, const QImage &channelB);
    
    // 通知colorbar更新的信号
    void colorbarDataUpdated(const QVector<uint16_t> &ticks, const QStringList &tickLabels);
};

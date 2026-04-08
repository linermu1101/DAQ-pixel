/******************************************************************************
 *
 * @file       imageprocessor.cpp
 * @brief      图像处理
 *
 * @author     linermu
 * @date       2025/10/28
 * @history
 *****************************************************************************/
#include "imageprocessor.h"
#include <QMutexLocker>
#include <QImage>

ImageProcessor::ImageProcessor(QObject *parent) : QObject(parent) {}
ImageProcessor::~ImageProcessor() {}


// 将原始14位像素数据转换为QImage
QImage ImageProcessor::toQImage(const QByteArray &pixelData, int width, int height) {
    QImage image(width, height, QImage::Format_RGB32);

    // 与MATLAB_new.txt保持一致的14位像素配置
    const int MAX_14BIT = 16383; // 14位像素最大值
    const uint8_t mask_FF = 0xFF; // 0xFF掩码（提取全部8位）

    // 计算字节偏移量（与MATLAB一致：每个像素单元4字节，包含两个14-bit通道）
    int bytesPerPixel = 4; // 每个像素单元占用4字节

    // 遍历像素数据，转换为QImage
    for (int y = 0; y < height; ++y) {
        for (int x = 0; x < width; ++x) {
            // 计算像素在数据中的位置
            int pixelOffset = y * width + x;
            int byteOffset = pixelOffset * bytesPerPixel;

            // 确保偏移量在有效范围内
            if (byteOffset + 3 < pixelData.size()) {
                // 读取4字节数据，与MATLAB_new.txt解析逻辑完全一致
                uint8_t b0 = static_cast<uint8_t>(pixelData.at(byteOffset));     // pixelA高6位
                uint8_t b1 = static_cast<uint8_t>(pixelData.at(byteOffset + 1)); // pixelA低8位
                uint8_t b2 = static_cast<uint8_t>(pixelData.at(byteOffset + 2)); // pixelB高6位
                uint8_t b3 = static_cast<uint8_t>(pixelData.at(byteOffset + 3)); // pixelB低8位

                // 解析pixelA（14位），与MATLAB_new.txt第278-281行一致
                uint16_t pixelA_high8 = b0 & mask_FF;  // 提取全部8位
                uint16_t pixelA = (pixelA_high8 << 8) | b1;  // 拼接为14位
                pixelA &= MAX_14BIT; // 确保14位有效

                // 将14位范围映射到0-255范围以在灰度图中显示
                int grayValue = static_cast<int>(static_cast<double>(pixelA) / MAX_14BIT * 255.0);

                // 设置像素值（RGB相同，形成灰度图）
                image.setPixel(x, y, qRgb(grayValue, grayValue, grayValue));
            } else {
                // 处理越界情况，设置为黑色
                image.setPixel(x, y, qRgb(0, 0, 0));
            }
        }
    }

    return image;
}

void ImageProcessor::processDualChannelData(const QVector<uint16_t> &rawData, int width, int height,
                                          QImage &channelA, QImage &channelB) {
    QMutexLocker locker(&m_mutex); // 加锁确保线程安全

    // 与MATLAB代码保持一致的14位像素值范围
    const uint16_t MAX_14BIT = 16383; // 14位最大值
    const int totalPixels = width * height;
    
    // 创建两个向量存储原始像素数据
    QVector<uint16_t> pixelDataA(totalPixels);
    QVector<uint16_t> pixelDataB(totalPixels);

    // 显式按照行优先、列顺序处理像素，确保竖条图案正确显示
    for (int row = 0; row < height; ++row) {
        for (int col = 0; col < width; ++col) {
            // 计算像素索引
            int pixelIndex = row * width + col;
            int baseIndex = pixelIndex * 2;

            // 确保索引有效
            if (baseIndex + 1 < rawData.size()) {
                // 提取A和B通道的像素值，应用14位掩码
                // 这与MATLAB代码中的像素处理逻辑完全一致
                pixelDataA[pixelIndex] = rawData[baseIndex] & MAX_14BIT;
                pixelDataB[pixelIndex] = rawData[baseIndex + 1] & MAX_14BIT;
            } else {
                // 数据不足时填充为0
                pixelDataA[pixelIndex] = 0;
                pixelDataB[pixelIndex] = 0;
            }
        }
    }

    // 为两个通道创建RGB32格式图像（支持彩色显示）
    channelA = QImage(width, height, QImage::Format_RGB32);
    channelB = QImage(width, height, QImage::Format_RGB32);
    
    // 直接使用带有像素数据的normalizeImage重载版本，确保正确应用彩色映射
    normalizeImage(pixelDataA, channelA);
    normalizeImage(pixelDataB, channelB);

    // 不再在处理器中直接发射信号，而是在AppCore中通过信号连接处理
}

void ImageProcessor::normalizeImage(const QVector<uint16_t> &pixelData, QImage &image) {
    if (image.isNull())
        return;

    // 14位像素的最大值（2^14 - 1）
    const uint16_t MAX_14BIT = 16383;

    // 获取图像尺寸
    int width = image.width();
    int height = image.height();

    // 确保像素数据量足够
    if (pixelData.size() < width * height)
        return;

    // 首先找到像素数据的实际最小值和最大值，类似MATLAB的自动范围调整
    uint16_t minPixelValue = MAX_14BIT;
    uint16_t maxPixelValue = 0;
    int dataSize = std::min(static_cast<int>(pixelData.size()), width * height);

    for (int i = 0; i < dataSize; ++i) {
        uint16_t pixelValue = pixelData[i] & MAX_14BIT;
        minPixelValue = std::min(minPixelValue, pixelValue);
        maxPixelValue = std::max(maxPixelValue, pixelValue);
    }

    // 如果没有有效数据或所有值都相同，使用默认范围
    if (minPixelValue > maxPixelValue || minPixelValue == maxPixelValue) {
        minPixelValue = 0;
        maxPixelValue = MAX_14BIT;
    }

    // 保存当前图像的数据范围
    m_currentMinValue = minPixelValue;
    m_currentMaxValue = maxPixelValue;

    // 生成自适应刻度
    getAdaptiveTicks(pixelData, MAX_14BIT, m_currentTicks, m_currentTickLabels);

    // 发送信号通知colorbar更新
    emit colorbarDataUpdated(m_currentTicks, m_currentTickLabels);

    // 创建QImage对象（使用RGB32格式以支持彩色显示）
    image = QImage(width, height, QImage::Format_RGB32);

    // 遍历所有像素进行处理，应用Jet色图，直接映射原始计数值
    for (int y = 0; y < height; ++y) {
        for (int x = 0; x < width; ++x) {
            // 计算像素索引
            int pixelIndex = y * width + x;

            QRgb jetColor;
            // 确保索引在有效范围内
            if (pixelIndex < pixelData.size()) {
                // 获取像素值并应用14位掩码
                uint16_t pixelValue = pixelData[pixelIndex] & MAX_14BIT;

                // 根据实际像素值范围进行映射到0-1范围，类似MATLAB的imshow(pixelAValues, [])
                double normalizedValue = static_cast<double>(pixelValue - minPixelValue) /
                                        static_cast<double>(maxPixelValue - minPixelValue);

                // 确保归一化值在0-1范围内
                if (normalizedValue < 0.0) normalizedValue = 0.0;
                if (normalizedValue > 1.0) normalizedValue = 1.0;

                // 应用Jet色图进行彩色化，数值小→蓝色，数值大→红色
                jetColor = jetColorMap(normalizedValue);
            } else {
                // 当索引超出范围时，使用黑色填充
                jetColor = qRgb(0, 0, 0);
            }
            
            image.setPixel(x, y, jetColor);
        }
    }
}

// 实现void normalizeImage(QImage &image)函数
void ImageProcessor::normalizeImage(QImage &image) {
    if (image.isNull())
        return;

    // 首先找到图像中的实际最小值和最大值
    int minGrayValue = 255;
    int maxGrayValue = 0;
    int width = image.width();
    int height = image.height();

    // 收集实际像素数据用于生成刻度
    QVector<uint16_t> actualPixelData;
    actualPixelData.reserve(width * height);

    // 获取图像的灰度值范围并收集像素数据
    for (int y = 0; y < height; ++y) {
        for (int x = 0; x < width; ++x) {
            QRgb pixel = image.pixel(x, y);
            int grayValue = qGray(pixel); // 计算灰度值
            minGrayValue = std::min(minGrayValue, grayValue);
            maxGrayValue = std::max(maxGrayValue, grayValue);
            actualPixelData.append(static_cast<uint16_t>(grayValue));
        }
    }

    // 避免除零错误
    if (minGrayValue > maxGrayValue || minGrayValue == maxGrayValue) {
        minGrayValue = 0;
        maxGrayValue = 255;
    }

    // 保存当前图像的数据范围
    m_currentMinValue = minGrayValue;
    m_currentMaxValue = maxGrayValue;

    // 遍历图像，应用Jet色图
    for (int y = 0; y < height; ++y) {
        for (int x = 0; x < width; ++x) {
            // 获取原始像素值
            QRgb pixel = image.pixel(x, y);

            // 计算灰度值
            int grayValue = qGray(pixel);

            // 根据实际像素值范围进行归一化到0-1范围
            double normalizedValue = static_cast<double>(grayValue - minGrayValue) /
                                    static_cast<double>(maxGrayValue - minGrayValue);

            // 确保归一化值在0-1范围内
            if (normalizedValue < 0.0) normalizedValue = 0.0;
            if (normalizedValue > 1.0) normalizedValue = 1.0;

            // 应用Jet色图
            QRgb jetColor = jetColorMap(normalizedValue);
            image.setPixel(x, y, jetColor);
        }
    }

    // 14位像素的最大值
    const uint16_t MAX_14BIT = 16383;

    // 使用实际图像像素数据生成自适应刻度
    getAdaptiveTicks(actualPixelData, MAX_14BIT, m_currentTicks, m_currentTickLabels);

    // 发送信号通知colorbar更新
    emit colorbarDataUpdated(m_currentTicks, m_currentTickLabels);
}

// 自适应刻度生成函数，完全按照MATLAB代码实现
void ImageProcessor::getAdaptiveTicks(const QVector<uint16_t> &data, uint16_t maxFullScale, QVector<uint16_t> &ticks, QStringList &tickLabels) {
    if (data.isEmpty()) {
        // 数据为空时使用默认刻度
        ticks << 0 << maxFullScale/4 << maxFullScale/2 << 3*maxFullScale/4 << maxFullScale;
        for (uint16_t tick : ticks) {
            tickLabels << QString::number(tick);
        }
        return;
    }

    // 获取数据范围（转换为double进行运算，避免整数类型冲突）
    double dataMin = static_cast<double>(*std::min_element(data.begin(), data.end()));
    double dataMax = static_cast<double>(*std::max_element(data.begin(), data.end()));
    double maxScale = static_cast<double>(maxFullScale);

    // 如果没有有效数据，使用默认范围
    if (dataMin > dataMax) {
        dataMin = 0;
        dataMax = maxScale;
    }

    // 计算实际显示上限（取数据最大值和满量程的较小值）
    double displayMax = std::min(dataMax, maxScale);

    // 生成5个均匀刻度，类似MATLAB的linspace
    const int numTicks = 5;
    ticks.resize(numTicks);
    tickLabels.clear();

    // 计算刻度间隔
    double interval = (displayMax - dataMin) / (numTicks - 1);

    // 生成刻度值并转换为整数
    for (int i = 0; i < numTicks; ++i) {
        double tickValue = dataMin + i * interval;
        // 四舍五入为整数
        tickValue = qRound(tickValue);
        // 确保在有效范围内
        tickValue = std::max(tickValue, dataMin);
        tickValue = std::min(tickValue, maxScale);

        ticks[i] = static_cast<uint16_t>(tickValue);
        tickLabels << QString::number(ticks[i]);
    }
}

// Jet色图映射函数，作为ImageProcessor的静态成员函数，严格按照蓝→青→黄→红的渐变实现
QRgb ImageProcessor::jetColorMap(double value) {
    // value should be in [0, 1] range
    if (value < 0.0) value = 0.0;
    if (value > 1.0) value = 1.0;

    // Jet colormap implementation: blue -> cyan -> yellow -> red
    double r, g, b;

    if (value < 0.25) {
        // Blue to Cyan
        r = 0.0;
        g = 4.0 * value;
        b = 1.0;
    } else if (value < 0.5) {
        // Cyan to Yellow（修正了原始代码中的错误，应该是青→黄而不是青→绿）
        r = 4.0 * (value - 0.25);
        g = 1.0;
        b = 1.0 - 4.0 * (value - 0.25);
    } else if (value < 0.75) {
        // Yellow to Orange
        r = 1.0;
        g = 1.0 - 4.0 * (value - 0.5);
        b = 0.0;
    } else {
        // Orange to Red
        r = 1.0;
        g = 0.0;
        b = 0.0;
    }

    return qRgb(static_cast<int>(r * 255), static_cast<int>(g * 255), static_cast<int>(b * 255));
}

QImage ImageProcessor::normalizeImage(const QImage &inputImage) {
    if (inputImage.isNull())
        return QImage();

    // 获取图像尺寸
    int width = inputImage.width();
    int height = inputImage.height();

    // 14位像素的最大值
    const uint16_t MAX_14BIT = 16383;

    // 创建结果图像
    QImage resultImage(width, height, QImage::Format_RGB32);

    // 首先找到图像中的实际最小值和最大值
    int minGrayValue = 255;
    int maxGrayValue = 0;

    // 收集实际像素数据用于生成刻度
    QVector<uint16_t> actualPixelData;
    actualPixelData.reserve(width * height);

    // 获取图像的灰度值范围并收集像素数据
    for (int y = 0; y < height; ++y) {
        for (int x = 0; x < width; ++x) {
            QRgb pixel = inputImage.pixel(x, y);
            int grayValue = qGray(pixel); // 计算灰度值
            minGrayValue = std::min(minGrayValue, grayValue);
            maxGrayValue = std::max(maxGrayValue, grayValue);
            actualPixelData.append(static_cast<uint16_t>(grayValue));
        }
    }

    // 避免除零错误
    if (minGrayValue == maxGrayValue) {
        maxGrayValue = minGrayValue + 1;
    }

    // 保存当前图像的数据范围
    m_currentMinValue = minGrayValue;
    m_currentMaxValue = maxGrayValue;

    // 遍历图像，应用Jet色图
    for (int y = 0; y < height; ++y) {
        for (int x = 0; x < width; ++x) {
            // 获取原始像素值
            QRgb pixel = inputImage.pixel(x, y);

            // 计算灰度值
            int grayValue = qGray(pixel);

            // 根据实际像素值范围进行归一化到0-1范围
            double normalizedValue = static_cast<double>(grayValue - minGrayValue) /
                                    static_cast<double>(maxGrayValue - minGrayValue);

            // 确保归一化值在0-1范围内
            if (normalizedValue < 0.0) normalizedValue = 0.0;
            if (normalizedValue > 1.0) normalizedValue = 1.0;

            // 应用Jet色图
            QRgb jetColor = jetColorMap(normalizedValue);
            resultImage.setPixel(x, y, jetColor);
        }
    }

    // 使用实际图像像素数据生成自适应刻度
    getAdaptiveTicks(actualPixelData, MAX_14BIT, m_currentTicks, m_currentTickLabels);

    // 发送信号通知colorbar更新
    emit colorbarDataUpdated(m_currentTicks, m_currentTickLabels);

    return resultImage;
}

void ImageProcessor::getCurrentDataRange(uint16_t &minValue, uint16_t &maxValue) {
    QMutexLocker locker(&m_mutex);
    minValue = m_currentMinValue;
    maxValue = m_currentMaxValue;
}

void ImageProcessor::getCurrentTicks(QVector<uint16_t> &ticks, QStringList &tickLabels) {
    QMutexLocker locker(&m_mutex);
    ticks = m_currentTicks;
    tickLabels = m_currentTickLabels;
}


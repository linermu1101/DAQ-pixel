/******************************************************************************
 *
 * @file       frameparser.cpp
 * @brief      数据帧解析
 *
 * @author     linermu
 * @date       2025/10/28
 * @history
 *****************************************************************************/
#include "frameparser.h"
#include <QtGlobal>
#include <QDebug>
#include <QRandomGenerator>
#include <QMutexLocker>

FrameParser::FrameParser(QObject *parent)
    : QObject(parent)
{
}

void FrameParser::appendData(const QByteArray &data)
{
    // 使用互斥锁保护共享资源，确保线程安全
    QMutexLocker locker(&m_mutex);

    // 添加数据接收日志，跟踪数据块大小
    qDebug() << "FrameParser: 接收数据块大小" << data.size() << "字节，当前缓冲区大小:" << m_buffer.size() + data.size() << "字节";
    m_buffer.append(data);
    tryParse();
}

void FrameParser::tryParse()
{
    // 由于此方法在appendData中被调用，而appendData已加锁，所以这里无需再加锁

    // 根据《像素探测器上位机需求说明.pdf》2.2节：
    // 帧头4字节: 0x33 0xCC [ID] 0x69
    // 像素区域: 128行 x 576列（原），现256*288（6*1变为3*2），每像素4字节，包含两个14-bit通道（A,B）。
    const int headerLen = 4;
    const int width = 288;
    const int height = 256;
    const int pixels = width * height;            // 73728
    const int bytesPerPixel = 4;                  // A(2B) + B(2B)
    const int frameLen = headerLen + pixels * bytesPerPixel; // 294916

    // 与MATLAB重构代码保持一致的帧头定义
    const uint8_t HEADER_BYTE0 = 0x33;
    const uint8_t HEADER_BYTE1 = 0xCC;
    const uint8_t HEADER_BYTE3 = 0x69;

    // 解析循环：查找帧头，若剩余数据不足一个完整帧则等待更多数据
    int searchPos = 0;
    while (m_buffer.size() - searchPos >= headerLen) {
        // 手动查找帧头（第三字节为ID，不固定；低2位可作为帧编号）
        int pos = -1;
        const int maxPos = m_buffer.size() - headerLen;
        for (int i = searchPos; i <= maxPos; ++i) {
            const unsigned char b0 = static_cast<unsigned char>(m_buffer[i]);
            const unsigned char b1 = static_cast<unsigned char>(m_buffer[i+1]);
            const unsigned char b3 = static_cast<unsigned char>(m_buffer[i+3]);
            if (b0 == HEADER_BYTE0 && b1 == HEADER_BYTE1 && b3 == HEADER_BYTE3) { pos = i; break; }
        }
        if (pos < 0) {
            // 未找到帧头，丢弃前面无用数据，避免缓冲无限增长
            if (m_buffer.size() > headerLen) {
                m_buffer.remove(0, m_buffer.size() - headerLen);
            }
            break;
        }
        // 若不够一个完整帧，保留从帧头开始的后续数据，等待下一次append
        if (m_buffer.size() - pos < frameLen) {
            // 压缩前部无用数据，仅保留从帧头起
            if (pos > 0) m_buffer.remove(0, pos);
            break;
        }

        // 取出完整帧
        QByteArray frameData = m_buffer.mid(pos, frameLen);
        // 移除至帧尾
        m_buffer.remove(0, pos + frameLen);

        // 帧ID（可选）
        const unsigned char idByte = static_cast<unsigned char>(frameData[2]);
        const int frameId = (idByte & 0x03); // 低2位作为编号(0..3)，具体可按需求扩展

        // 在生产环境中减少调试日志输出，仅保留关键信息
        qDebug() << "FrameParser: 成功解析一帧数据，帧ID:" << frameId << ", 帧大小:" << frameLen << "字节, 剩余缓冲区:" << m_buffer.size() << "字节";

        // 解析像素：每像素4字节，两路14-bit
        const unsigned char *payload = reinterpret_cast<const unsigned char*>(frameData.constData() + headerLen);

        QSharedPointer<Frame> f(new Frame);
        f->frameId = frameId;
        f->pixelData.resize(pixels * 2); // 为两个通道预留空间，每像素两个uint16_t

        // 按照MATLAB重构代码的像素提取逻辑，确保竖条图案正确显示
        // 不进行位扩展，保持原始14位像素值范围[0-16383]
        // 交错存储A和B通道数据，每两个连续元素组成一对像素

        // 确保按照行优先、列顺序正确提取像素，以显示竖条图案
        int parsedRows = 0;
        int parsedPixels = 0;
        int skippedPixels = 0;

        // 计算实际可解析的像素数
        int payloadSize = frameLen - headerLen;
        int actualPixels = payloadSize / bytesPerPixel;
        qDebug() << "FrameParser: 实际可解析像素数:" << actualPixels << "，预期像素数:" << pixels;

        for (int row = 0; row < height; ++row) {
            bool rowParsed = false;
            for (int col = 0; col < width; ++col) {
                // 计算当前像素的索引
                int i = row * width + col;

                // 初始化像素值为默认值（0）
                uint16_t a14 = 0;
                uint16_t b14 = 0;

                // 只有当索引有效时才提取像素值
                if (i < actualPixels) {
                    const int base = i * bytesPerPixel;

                    // 提取4字节数据
                    const unsigned char b0 = payload[base + 0];
                    const unsigned char b1 = payload[base + 1];
                    const unsigned char b2 = payload[base + 2];
                    const unsigned char b3 = payload[base + 3];

                    // 尝试修改掩码以提取b0和b2的全部8位数据
                    // 如果FPGA发送的数据中b0和b2的高2位也包含有效数据，使用0xFF掩码
                    const uint8_t mask_FF = 0xFF;
                    const uint16_t validPixelMask = 0x3FFF;
                    a14 = static_cast<uint16_t>(((uint16_t(b0 & mask_FF) << 8) | uint16_t(b1)) & validPixelMask);
                    b14 = static_cast<uint16_t>(((uint16_t(b2 & mask_FF) << 8) | uint16_t(b3)) & validPixelMask);

                    rowParsed = true;
                    parsedPixels++;
                } else {
                    skippedPixels++;
                    if (skippedPixels < 10) { // 只记录前10个跳过的像素
                        qDebug() << "FrameParser: 警告: 像素索引越界! row:" << row << "col:" << col << "i:" << i << "actualPixels:" << actualPixels;
                    } else if (skippedPixels == 10) {
                        qDebug() << "FrameParser: 警告: 更多像素索引越界，停止记录...";
                    }
                }

                // 交错存储A和B通道数据，确保与MATLAB代码一致的像素排列顺序
                f->pixelData[i * 2] = a14;
                f->pixelData[i * 2 + 1] = b14;
            }
            if (rowParsed) {
                parsedRows++;
            }
        }

        // 添加调试日志，检查实际解析的行数和像素数
        qDebug() << "FrameParser: 实际解析的行数:" << parsedRows << "，预期行数:" << height;
        qDebug() << "FrameParser: 实际解析的像素数:" << parsedPixels << "，预期像素数:" << pixels;
        qDebug() << "FrameParser: 跳过的像素数:" << skippedPixels;

        // 发射信号，通知解析完成
        emit frameParsed(f);
        // 继续查找下一帧（searchPos从0开始，因为m_buffer已移除至pos+frameLen）
        searchPos = 0;
    }
}



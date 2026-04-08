#ifndef FRAME_H
#define FRAME_H

#include <QVector>
#include <QDateTime>

struct Frame
{
    int frameId = 0;                    // 帧编号
    QVector<uint16_t> pixelData;        // 像素数据（单通道 16-bit）
    QDateTime timestamp;                // 时间戳（可选）

    Frame() {
        timestamp = QDateTime::currentDateTime();
    }
};

#endif // FRAME_H

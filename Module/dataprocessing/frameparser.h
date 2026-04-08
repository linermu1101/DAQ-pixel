#ifndef FRAMEPARSER_H
#define FRAMEPARSER_H

#include <QObject>
#include <QByteArray>
#include <QSharedPointer>
#include <QMutex>
#include "frame.h"

class FrameParser : public QObject
{
    Q_OBJECT
public:
    explicit FrameParser(QObject *parent = nullptr);

    // 向缓冲区追加数据
    void appendData(const QByteArray &data);

signals:
    // 当解析出完整帧后发出
    void frameParsed(QSharedPointer<Frame> frame);

private:
    QByteArray m_buffer;
    QMutex m_mutex; // 用于保护共享资源的互斥锁
    void tryParse();
};

#endif // FRAMEPARSER_H

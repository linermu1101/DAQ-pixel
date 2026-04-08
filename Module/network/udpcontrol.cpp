/******************************************************************************
 *
 * @file       udpcontrol.cpp
 * @brief      UDP/RBCP 控制与通信封装
 *
 * @author     linermu
 * @date       2025/10/28
 * @history
 *****************************************************************************/
#include "udpcontrol.h"
#include <QUdpSocket>
#include <QDebug>
#include <QMutex>
#include "SiTcpRbcpLib2.h"


UdpControl::UdpControl(QObject *parent) : QObject(parent) {
    m_socket = new QUdpSocket(this);
    connect(m_socket, &QUdpSocket::readyRead, this, &UdpControl::onReadyRead);
}
UdpControl::~UdpControl() {
    if (m_rbcp) { delete m_rbcp; m_rbcp = nullptr; }
}
void UdpControl::configure(const QHostAddress &addr, quint16 port) {
    m_target = addr; m_port = port;
    emit log(QString("UDP target set %1:%2").arg(m_target.toString()).arg(m_port));
    // init RBCP backend
    try {
        if (m_rbcp) { delete m_rbcp; m_rbcp = nullptr; }
        m_rbcp = new SiTcpRbcpLib2::SiTcpRbcp(m_target.toString().toStdString().c_str(), m_port, m_timeoutMs);
        emit log(QString("RBCP backend ready %1:%2 timeout=%3ms").arg(m_target.toString()).arg(m_port).arg(m_timeoutMs));
    } catch (const SiTcpRbcpLib2::SiTcpRbcpException &ex) {
        emit log(QString("RBCP init failed: %1").arg(ex.what()));
    } catch (...) {
        emit log("RBCP init failed: unknown error");
    }
}

void UdpControl::setTimeoutMs(unsigned int msec) {
    m_timeoutMs = msec;
    if (m_rbcp) {
        try { m_rbcp->SetTimeout(m_timeoutMs); emit log(QString("RBCP timeout set %1ms").arg(m_timeoutMs)); }
        catch (...) { emit log("RBCP set timeout failed"); }
    }
}

int UdpControl::buildRbcpPacket(QByteArray &out, bool isWrite, uint8_t id, uint32_t addr, const QByteArray &payload) {
    Q_UNUSED(isWrite); Q_UNUSED(id); Q_UNUSED(addr); Q_UNUSED(payload);
    // Deprecated when using SiTcpRbcpLib2 backend. Keep stub to avoid breaking callers.
    out.clear();
    return 0;
}


bool UdpControl::sendRbcpWrite(uint32_t addr, const QByteArray &payload) {
    // 添加互斥锁保护，避免多线程同时访问导致的ID冲突
    static QMutex mutex;
    QMutexLocker locker(&mutex);

    if (m_rbcp) {
        try {
            unsigned int length = static_cast<unsigned int>(payload.size());
            if (length > SiTcpRbcpLib2::SiTcpRbcp::MAX_DATA_LEN) {
                emit log("RBCP write length too large");
                return false;
            }

            // 创建数据副本以避免在多线程环境中的数据竞争
            QByteArray payloadCopy = payload;
            unsigned char *buf = reinterpret_cast<unsigned char*>(payloadCopy.data());

            static int log_counter = 0;
            // 确保在发送前m_rbcp仍然有效
            if (m_rbcp) {
                m_rbcp->WriteBytes(buf, addr, length);
                ++log_counter;
                if(log_counter % 2000 == 0){
                    emit log(QString("已发送2000条UDP数据"));
                    emit log(QString("RBCP write ACK ok addr=0x%1 len=%2")
                             .arg(QString::number(addr,16).rightJustified(8,'0')).arg(length));
                    // 打印发送的数据十六进制
                    emit log(QString("RBCP write sent data: 0x%1").arg(QString(payload.toHex(' '))));
                }
            }
            // RBCP 写操作仅有 ACK，无负载响应
            return true;
        } catch (const SiTcpRbcpLib2::SiTcpRbcpException &ex) {
            emit log(QString("RBCP write failed: %1").arg(ex.what()));
            return false;
        } catch (const std::bad_alloc &) {
            emit log("RBCP write failed: memory allocation error");
            return false;
        } catch (...) {
            emit log("RBCP write failed: unknown error");
            return false;
        }
    }
    // Fallback: raw UDP (not recommended). Keep for backward compatibility.
    QByteArray pkt;
    buildRbcpPacket(pkt, true, 1, addr, payload);
    qint64 n = m_socket->writeDatagram(pkt, m_target, m_port);
    // 输出发送的数据内容
    emit log(QString("UDP sent %1 bytes: %2").arg(n).arg(QString(pkt.toHex(' '))));
    return n>0;
}


bool UdpControl::sendRbcpRead(uint32_t addr, uint8_t len) {
    // 添加互斥锁保护，避免多线程同时访问导致的ID冲突
    static QMutex mutex;
    QMutexLocker locker(&mutex);

    if (m_rbcp) {
        try {
            unsigned int length = static_cast<unsigned int>(len);
            if (length > SiTcpRbcpLib2::SiTcpRbcp::MAX_DATA_LEN) {
                emit log("RBCP read length too large");
                return false;
            }

            QByteArray resp;
            resp.resize(int(length));
            unsigned char *dst = reinterpret_cast<unsigned char*>(resp.data());

            // 确保在读取前m_rbcp仍然有效
            if (m_rbcp) {
                unsigned char *ret = m_rbcp->ReadBytes(dst, addr, length);
                if (ret != dst) {
                    // library returned internal buffer; copy out
                    memcpy(dst, ret, length);
                }

                emit log(QString("RBCP read ok addr=0x%1 len=%2 resp=%3")
                        .arg(QString::number(addr,16).rightJustified(8,'0'))
                        .arg(length)
                        .arg(QString(resp.toHex(' '))));

                // 复制响应数据后再发送信号，避免数据竞争
                emit rbcpResponse(resp);
            }
            return true;
        } catch (const SiTcpRbcpLib2::SiTcpRbcpException &ex) {
            emit log(QString("RBCP read failed: %1").arg(ex.what()));
            return false;
        } catch (const std::bad_alloc &) {
            emit log("RBCP read failed: memory allocation error");
            return false;
        } catch (...) {
            emit log("RBCP read failed: unknown error");
            return false;
        }
    }
    // Fallback: raw UDP (not recommended)
    QByteArray pkt;
    buildRbcpPacket(pkt, false, 2, addr, QByteArray());
    qint64 n = m_socket->writeDatagram(pkt, m_target, m_port);
    // 输出发送的数据内容（读请求包）
    emit log(QString("UDP sent %1 bytes (read): %2").arg(n).arg(QString(pkt.toHex(' '))));
    return n>0;
}


void UdpControl::onReadyRead() {
    // 添加互斥锁保护，避免在处理响应时与其他操作冲突
    static QMutex mutex;
    QMutexLocker locker(&mutex);

    // 限制单次处理的数据包数量，避免长时间占用互斥锁
    int maxPacketsToProcess = 10; // 一次最多处理10个数据包
    int processedPackets = 0;

    while (m_socket->hasPendingDatagrams() && processedPackets < maxPacketsToProcess) {
        try {
            // 安全获取数据包大小
            qint64 pendingSize = m_socket->pendingDatagramSize();
            if (pendingSize <= 0 || pendingSize > 65536) { // 合理的大小限制
                // 跳过无效大小的数据包
                m_socket->readDatagram(nullptr, 0);
                continue;
            }

            QByteArray datagram;
            datagram.resize(static_cast<int>(pendingSize));

            // 读取数据包
            qint64 bytesRead = m_socket->readDatagram(datagram.data(), datagram.size());
            if (bytesRead > 0) {
                // 确保响应数据有效
                if (datagram.size() > 0) {
                    // 复制数据后再发送信号，避免数据竞争
                    QByteArray responseCopy = datagram;
                    emit rbcpResponse(responseCopy);
                }
                processedPackets++;
            }
        } catch (const std::bad_alloc &) {
            emit log("UDP read failed: memory allocation error");
            // 尝试跳过这个数据包
            m_socket->readDatagram(nullptr, 0);
        } catch (...) {
            emit log("UDP read failed: unknown error");
            // 尝试跳过这个数据包
            m_socket->readDatagram(nullptr, 0);
        }
    }

    // 如果还有未处理的数据包，确保事件循环继续处理
    if (m_socket->hasPendingDatagrams()) {
        QMetaObject::invokeMethod(this, "onReadyRead", Qt::QueuedConnection);
    }
}

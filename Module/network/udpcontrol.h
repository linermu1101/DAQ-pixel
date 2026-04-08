#pragma once


#include <QObject>
#include <QHostAddress>
#include <QTimer>


class QUdpSocket;

namespace SiTcpRbcpLib2 { class SiTcpRbcp; }

class UdpControl : public QObject {
    Q_OBJECT
public:
    explicit UdpControl(QObject *parent=nullptr);
    ~UdpControl();


    void configure(const QHostAddress &addr, quint16 port);
    bool sendRbcpWrite(uint32_t addr, const QByteArray &payload);
    bool sendRbcpRead(uint32_t addr, uint8_t len);
    void setTimeoutMs(unsigned int msec);

signals:
    void rbcpResponse(const QByteArray &resp);
    void log(const QString &msg);


private slots:
    void onReadyRead();


private:
    int buildRbcpPacket(QByteArray &out, bool isWrite, uint8_t id, uint32_t addr, const QByteArray &payload);


    QUdpSocket *m_socket = nullptr;
    QHostAddress m_target;
    quint16 m_port = 0;
    QTimer *m_retryTimer = nullptr; // for retransmit/timeout

    // RBCP backend using SiTcpRbcpLib2 (preferred)
    SiTcpRbcpLib2::SiTcpRbcp *m_rbcp = nullptr;
    unsigned int m_timeoutMs = 200;
};

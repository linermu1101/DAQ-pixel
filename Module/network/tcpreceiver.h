#pragma once


#include <QObject>
#include <QHostAddress>


class QTcpServer;
class QTcpSocket;


class TcpReceiver : public QObject {
    Q_OBJECT
public:
    enum Mode { ServerMode, ClientMode };
    explicit TcpReceiver(QObject *parent=nullptr);
    ~TcpReceiver();


    void configure(Mode mode, const QHostAddress &ip, quint16 port);
    bool start();
    void stop();


signals:
    void connected();
    void disconnected();
    void dataReady(const QByteArray &chunk);
    void log(const QString &msg);


private slots:
    void onNewConnection();
    void onSocketReadyRead();
    void onSocketDisconnected();


private:
    Mode m_mode = ServerMode;
    QHostAddress m_ip;
    quint16 m_port = 0;
    QTcpServer *m_server = nullptr;
    QTcpSocket *m_socket = nullptr;
};

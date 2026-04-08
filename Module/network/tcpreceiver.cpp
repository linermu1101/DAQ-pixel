/******************************************************************************
 *
 * @file       tcpreceiver.cpp
 * @brief      TCP数据接收与帧流入口
 *
 * @author     linermu
 * @date       2025/10/28
 * @history
 *****************************************************************************/
#include "tcpreceiver.h"
#include <QTcpServer>
#include <QTcpSocket>
#include <QDebug>


TcpReceiver::TcpReceiver(QObject *parent) : QObject(parent) {}
TcpReceiver::~TcpReceiver() { stop(); }


void TcpReceiver::configure(Mode mode, const QHostAddress &ip, quint16 port) {
    m_mode = mode; m_ip = ip; m_port = port;
}


bool TcpReceiver::start() {
    if (m_mode == ServerMode) {
        if (!m_server) m_server = new QTcpServer(this);
        connect(m_server, &QTcpServer::newConnection, this, &TcpReceiver::onNewConnection);
        bool ok = m_server->listen(m_ip, m_port);
        if (!ok) emit log(QString("TCP listen failed: %1").arg(m_server->errorString()));
        else emit log(QString("TCP listening %1:%2").arg(m_ip.toString()).arg(m_port));
        return ok;
    } else {
        // Client mode: actively connect to remote server
        if (!m_socket) m_socket = new QTcpSocket(this);
        connect(m_socket, &QTcpSocket::readyRead, this, &TcpReceiver::onSocketReadyRead);
        connect(m_socket, &QTcpSocket::disconnected, this, &TcpReceiver::onSocketDisconnected);
        m_socket->connectToHost(m_ip, m_port);
        if (!m_socket->waitForConnected(2000)) {
            emit log(QString("TCP connect failed: %1").arg(m_socket->errorString()));
            return false;
        }
        emit connected();
        emit log(QString("TCP connected %1:%2").arg(m_ip.toString()).arg(m_port));
        return true;
    }
}


void TcpReceiver::stop() {
    if (m_socket) { m_socket->disconnectFromHost(); m_socket->deleteLater(); m_socket = nullptr; }
    if (m_server) { m_server->close(); m_server->deleteLater(); m_server = nullptr; }
}


void TcpReceiver::onNewConnection() {
    if (!m_server) return;
    m_socket = m_server->nextPendingConnection();
    connect(m_socket, &QTcpSocket::readyRead, this, &TcpReceiver::onSocketReadyRead);
    connect(m_socket, &QTcpSocket::disconnected, this, &TcpReceiver::onSocketDisconnected);
    emit connected();
}


void TcpReceiver::onSocketReadyRead() {
    if (!m_socket) return;
    QByteArray chunk = m_socket->readAll();

    // 添加详细的TCP接收日志，记录每次接收的字节数，但避免直接输出二进制数据
    qDebug() << "TCP接收:" << chunk.size() << "字节, 可用字节:" << m_socket->bytesAvailable() << "字节";

    // 只输出数据块大小的日志，不直接输出二进制内容
    emit log(QString("TCP接收数据块: %1 字节").arg(chunk.size()));

    // 对于调试，可以输出数据块的前几个字节作为十六进制格式
    if (chunk.size() > 0) {
        int previewSize = qMin(16, chunk.size()); // 只预览前16个字节
        QString hexPreview = QByteArray(chunk.constData(), previewSize).toHex(' ');
        QString txt = "数据块预览(前%1字节): %2";//创建模板，不需要每次都再去QString同样的"数据块预览(前%1字节): %2，就像这样：QString txt = QString("数据块预览(前%1字节): %2").arg(previewSize).arg(hexPreview);
        emit log(txt.arg(previewSize).arg(hexPreview));
        qDebug() << "数据块预览(前" << previewSize << "字节):" << hexPreview;
    }

    emit dataReady(chunk);
}


void TcpReceiver::onSocketDisconnected() {
    emit disconnected();
    if (m_socket) { m_socket->deleteLater(); m_socket = nullptr; }
}

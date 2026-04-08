/******************************************************************************
 *
 * @file       widget.cpp
 * @brief      UDP模拟接收端界面与日志显示
 *
 * @author     linermu
 * @date       2025/10/28
 * @history
 *****************************************************************************/
#include "widget.h"
#include <QApplication>
#include <QDateTime>
#include <QMessageBox>
#include <QHostInfo>
#include <QNetworkInterface>

// RBCP协议常量
const quint8 RBCP_VER = 0xFF;
const quint8 RBCP_CMD_READ = 0xC0;
const quint8 RBCP_CMD_WRITE = 0x80;
// 修正：ACK/BusError为标志位而非命令类型
const quint8 RBCP_FLAG_ACK = 0x08;      // ACK 标志
const quint8 RBCP_FLAG_BUSERR = 0x01;   // 总线错误标志

serverWidget::serverWidget(QWidget *parent)
    : QWidget(parent)
    , tcpServer(nullptr)
    , tcpSocket(nullptr)
    , udpSocket(nullptr)
    , packetIdCounter(0)
{
    initializeRegisters();
    setupUI();
    setupTcpServer();
    setupUdpServer();
}

serverWidget::~serverWidget()
{
    if (tcpSocket) {
        tcpSocket->close();
    }
    if (tcpServer) {
        tcpServer->close();
    }
    if (udpSocket) {
        udpSocket->close();
    }
}

void serverWidget::initializeRegisters()
{
    // 初始化设备寄存器 - 根据您的PDF文档设置默认值

    // 全局DAC配置
    deviceRegisters[0x00010000] = 0x81;  // 调试模式
    deviceRegisters[0x00010001] = 0x6E;  // Vth1_dac10<0>
    deviceRegisters[0x00010002] = 0x6E;  // Vth1_dac10<1>
    deviceRegisters[0x00010003] = 0x6E;  // Vth1_dac10<2>
    deviceRegisters[0x00010004] = 0x6E;  // Vth1_dac10<3>
    deviceRegisters[0x00010005] = 0x6E;  // Vth2_dac10<0>
    deviceRegisters[0x00010006] = 0x6E;  // Vth2_dac10<1>
    deviceRegisters[0x00010007] = 0x6E;  // Vth2_dac10<2>
    deviceRegisters[0x00010008] = 0x6E;  // Vth2_dac10<3>
    deviceRegisters[0x00010009] = 0x2A;  // TDACVpStep
    deviceRegisters[0x0001000A] = 0x2A;  // TDACVpMain
    deviceRegisters[0x0001000B] = 0x2A;  // PrmpVn
    deviceRegisters[0x0001000C] = 0x2A;  // PrmpVp
    deviceRegisters[0x0001000D] = 0x54;  // CalBufVn
    deviceRegisters[0x0001000E] = 0x2A;  // ShVnFdbk
    deviceRegisters[0x0001000F] = 0x2A;  // ShVn
    deviceRegisters[0x00010010] = 0x2A;  // PrmpVpFdbkLow
    deviceRegisters[0x00010011] = 0x05;  // PrmpVnFdbk
    deviceRegisters[0x00010012] = 0x2A;  // ShVp
    deviceRegisters[0x00010013] = 0x14;  // DiscriVn
    deviceRegisters[0x00010014] = 0x7E;  // ShVpBuf
    deviceRegisters[0x00010015] = 0xFF;  // vcm
    deviceRegisters[0x00010016] = 0x2A;  // vthtest
    deviceRegisters[0x00010017] = 0x00;  // 正常工作模式

    // 控制寄存器
    deviceRegisters[0x00000001] = 0x00;  // 复位地址
    deviceRegisters[0x00000002] = 0x00;  // test_counter
    deviceRegisters[0x00000003] = 0x00;  // RSTB复位控制
    deviceRegisters[0x0001001F] = 0x00;  // DAC配置触发
    deviceRegisters[0x0002001F] = 0x00;  // 阵列配置触发

    // 阵列配置
    deviceRegisters[0x00020003] = 0x01;  // Cal_enable
    deviceRegisters[0x00020004] = 0x01;  // pol<1:0>
    deviceRegisters[0x00020005] = 0x00;  // VthD1<4:0>
    deviceRegisters[0x00020006] = 0x00;  // VthD2<4:0>
}

// ==================== RBCP协议处理 ====================

QByteArray serverWidget::processRbcpPacket(const QByteArray &packet, const QHostAddress &sender, quint16 port)
{
    if (packet.size() < 8) {
        udpReceiveText->append("❌ RBCP: 报文过短 (" + QString::number(packet.size()) + " 字节)");
        return QByteArray();
    }

    // 解析RBCP头部
    quint8 version = static_cast<quint8>(packet[0]);
    quint8 command = static_cast<quint8>(packet[1]);
    quint8 packetId = static_cast<quint8>(packet[2]);
    quint8 length = static_cast<quint8>(packet[3]);
    quint32 address = (static_cast<quint8>(packet[4]) << 24) |
                      (static_cast<quint8>(packet[5]) << 16) |
                      (static_cast<quint8>(packet[6]) << 8) |
                      (static_cast<quint8>(packet[7]));

    QString timestamp = QDateTime::currentDateTime().toString("hh:mm:ss");
    QString senderInfo = QString("%1:%2").arg(sender.toString()).arg(port);

    // ================== 通用 UDP 数据包输出（融合 onUdpReadyRead 格式） ==================
    {
        QString separator = QString().fill('-', 40);
        udpReceiveText->append("[" + timestamp + "] UDP数据包");
        udpReceiveText->append("来源: " + senderInfo);
        udpReceiveText->append("大小: " + QString::number(packet.size()) + " 字节");

        bool isText = true;
        for (char c : packet) {
            if (c == 0 || (c < 32 && c != '\n' && c != '\r' && c != '\t')) {
                isText = false;
                break;
            }
        }
        if (isText && !QString::fromUtf8(packet).trimmed().isEmpty()) {
            QString text = QString::fromUtf8(packet).trimmed();
            udpReceiveText->append("内容: " + text);
        } else {
            QString hex = packet.toHex(' ').left(100);
            udpReceiveText->append("数据: " + hex + (packet.size() > 50 ? "..." : ""));
        }
        udpReceiveText->append(separator);
    }
    // =============================================================================

    // 显示RBCP请求信息
    QString operation = (command == RBCP_CMD_READ) ? "读取" : "写入";
    udpReceiveText->append("[" + timestamp + "] RBCP " + operation + " 请求");
    udpReceiveText->append("来源: " + senderInfo);
    udpReceiveText->append("地址: 0x" + QString::number(address, 16).toUpper());
    udpReceiveText->append("长度: " + QString::number(length) + " 字节");
    udpReceiveText->append("包ID: " + QString::number(packetId));

    QByteArray response;

    try {
        if (command == RBCP_CMD_READ) {
            // 读取操作
            if (packet.size() != 8) {
                udpReceiveText->append("❌ RBCP: 读取请求长度错误");
                QByteArray dummy(length, '\x00');
                return makeRbcpReply(packet, dummy, true);
            }

            QByteArray data = handleRbcpRead(address, length);
            // 返回包含长度字节的数据
            response = makeRbcpReply(packet, data);

            // 显示读取的数据
            QString hexData = data.toHex(' ').toUpper();
            udpReceiveText->append("✅ 读取成功: " + hexData);

        } else if (command == RBCP_CMD_WRITE) {
            // 写入操作
            if (packet.size() != 8 + length) {
                udpReceiveText->append("❌ RBCP: 写入数据长度不匹配");
                // 为了兼容客户端库的包长校验，仍返回长度字段与请求一致并附带等长数据
                QByteArray dummy(length, '\x00');
                return makeRbcpReply(packet, dummy, true);
            }

            QByteArray writeData = packet.mid(8, length);
            bool success = handleRbcpWrite(address, writeData);

            // 为满足客户端库的长度检查，写应答也附带同样长度的数据（一般回显写入的数据）
            if (success) {
                response = makeRbcpReply(packet, writeData);
                QString hexData = writeData.toHex(' ').toUpper();
                udpReceiveText->append("✅ 写入成功: " + hexData);
            } else {
                // 总线错误：回复BUSERR，同时仍附带等长数据（可用全0或原数据）
                response = makeRbcpReply(packet, writeData, true);
                udpReceiveText->append("❌ 写入失败: 总线错误");
            }
        } else {
            udpReceiveText->append("❌ RBCP: 未知命令 0x" + QString::number(command, 16));
            QByteArray dummy(length, '\x00');
            return makeRbcpReply(packet, dummy, true);
        }
    } catch (const std::exception &e) {
        udpReceiveText->append("❌ RBCP处理异常: " + QString(e.what()));
        QByteArray dummy(length, '\x00');
        return makeRbcpReply(packet, dummy, true);
    }

    udpReceiveText->append("---");
    return response;
}

QByteArray serverWidget::makeRbcpReply(const QByteArray &request, const QByteArray &data, bool busError)
{
    QByteArray reply;

    // 从请求中取命令类型与长度
    const quint8 reqCmd = static_cast<quint8>(request[1]);   // 高4位：读0xC0/写0x80
    const quint8 reqLen = static_cast<quint8>(request[3]);

    // 头部
    reply.append(static_cast<char>(RBCP_VER));
    const quint8 replyCmd = (reqCmd & 0xF0) | RBCP_FLAG_ACK | (busError ? RBCP_FLAG_BUSERR : 0x00);
    reply.append(static_cast<char>(replyCmd));
    reply.append(request[2]);                    // 回显包ID
    reply.append(static_cast<char>(reqLen));     // 长度字段回显请求长度

    // 地址（原样回显）
    reply.append(request.mid(4, 4));

    // 数据：客户端库要求应答总长度为 header(8) + length，无论读写
    QByteArray payloadOut = data;
    if (payloadOut.size() < reqLen) {
        payloadOut.append(QByteArray(reqLen - payloadOut.size(), '\x00'));
    } else if (payloadOut.size() > reqLen) {
        payloadOut = payloadOut.left(reqLen);
    }
    reply.append(payloadOut);

    return reply;
}

QByteArray serverWidget::handleRbcpRead(uint32_t address, uint8_t length)
{
    QByteArray data;

    for (uint32_t i = 0; i < length; ++i) {
        uint32_t currentAddr = address + i;

        if (deviceRegisters.contains(currentAddr)) {
            data.append(static_cast<char>(deviceRegisters[currentAddr]));
        } else {
            // 对于不存在的地址，返回0
            data.append(static_cast<char>(0x00));
        }
    }

    return data;
}

bool serverWidget::handleRbcpWrite(uint32_t address, const QByteArray &data)
{
    // 检查地址是否有效（这里简化处理，实际应根据设备规格检查）
    if (address >= 0x00030000) {  // 假设0x00030000以上为无效地址
        return false;
    }

    // 写入数据到寄存器
    for (int i = 0; i < data.size(); ++i) {
        uint32_t currentAddr = address + i;
        deviceRegisters[currentAddr] = static_cast<quint8>(data[i]);

        // 特殊寄存器处理
        if (currentAddr == 0x00000001 && data[i] == 0x00) {
            udpReceiveText->append("🔁 设备复位命令执行");
        } else if (currentAddr == 0x00000002) {
            if (data[i] == 0x01) {
                udpReceiveText->append("🚪 GATE开启: test_counter = 1");
            } else if (data[i] == 0x00) {
                udpReceiveText->append("🚪 GATE关闭: test_counter = 0");
            }
        } else if (currentAddr == 0x0001001F && data[i] == 0x01) {
            udpReceiveText->append("⚡ DAC配置触发");
        } else if (currentAddr == 0x0002001F && data[i] == 0x03) {
            udpReceiveText->append("⚡ 阵列配置触发");
        }
    }

    return true;
}

// ==================== UDP数据接收处理 ====================

void serverWidget::onUdpReadyRead()
{
    while (udpSocket->hasPendingDatagrams()) {
        QByteArray datagram;
        datagram.resize(udpSocket->pendingDatagramSize());
        QHostAddress sender;
        quint16 senderPort;

        qint64 size = udpSocket->readDatagram(datagram.data(), datagram.size(), &sender, &senderPort);

        if (size > 0) {
            // 检查是否是RBCP报文
            if (size >= 8 && static_cast<quint8>(datagram[0]) == RBCP_VER) {
                // 处理RBCP报文并发送响应
                QByteArray response = processRbcpPacket(datagram, sender, senderPort);
                if (!response.isEmpty()) {
                    udpSocket->writeDatagram(response, sender, senderPort);
                }
            } else {
                // 普通UDP数据处理
                QString timestamp = QDateTime::currentDateTime().toString("hh:mm:ss");
                QString senderInfo = QString("%1:%2").arg(sender.toString()).arg(senderPort);

                udpReceiveText->append("[" + timestamp + "] UDP数据包");
                udpReceiveText->append("来源: " + senderInfo);
                udpReceiveText->append("大小: " + QString::number(size) + " 字节");

                // 判断数据类型
                bool isText = true;
                for (char c : datagram) {
                    if (c == 0 || (c < 32 && c != '\n' && c != '\r' && c != '\t')) {
                        isText = false;
                        break;
                    }
                }

                if (isText && !datagram.trimmed().isEmpty()) {
                    QString text = QString::fromUtf8(datagram).trimmed();
                    udpReceiveText->append("内容: " + text);
                } else {
                    QString hex = datagram.toHex(' ').left(100);
                    udpReceiveText->append("数据: " + hex + (size > 50 ? "..." : ""));
                }
                udpReceiveText->append("---");
            }

            // 自动滚动
            QTextCursor cursor = udpReceiveText->textCursor();
            cursor.movePosition(QTextCursor::End);
            udpReceiveText->setTextCursor(cursor);
        }
    }
}
void serverWidget::setupUI()
{
    // 设置窗口属性
    setWindowTitle("双协议服务器 - TCP:24 UDP:4660");
    setMinimumSize(800, 600);

    // 创建主布局
    QVBoxLayout *mainLayout = new QVBoxLayout(this);

    // 创建选项卡
    tabWidget = new QTabWidget(this);
    mainLayout->addWidget(tabWidget);

    // ==================== TCP界面 ====================
    tcpTab = new QWidget();
    QVBoxLayout *tcpLayout = new QVBoxLayout(tcpTab);

    // TCP状态标签
    tcpStatusLabel = new QLabel("TCP服务器状态: 正在启动...");
    tcpStatusLabel->setStyleSheet(""); // 交给全局样式表控制
    tcpLayout->addWidget(tcpStatusLabel);

    // TCP接收区域
    QGroupBox *tcpReceiveGroup = new QGroupBox("接收消息");
    QVBoxLayout *tcpReceiveLayout = new QVBoxLayout(tcpReceiveGroup);
    tcpReceiveText = new QTextEdit();
    tcpReceiveText->setReadOnly(true);
    tcpReceiveText->setPlaceholderText("TCP客户端发送的消息将显示在这里...");
    tcpReceiveText->setFont(QFont("Consolas", 10)); // 日志更易读
    tcpReceiveLayout->addWidget(tcpReceiveText);
    tcpLayout->addWidget(tcpReceiveGroup);

    // TCP发送区域
    QGroupBox *tcpSendGroup = new QGroupBox("发送消息");
    QVBoxLayout *tcpSendLayout = new QVBoxLayout(tcpSendGroup);
    tcpSendText = new QTextEdit();
    tcpSendText->setMaximumHeight(80);
    tcpSendText->setPlaceholderText("输入要发送给客户端的消息...");
    tcpSendText->setFont(QFont("Microsoft YaHei", 10));
    tcpSendLayout->addWidget(tcpSendText);

    // TCP按钮布局
    QHBoxLayout *tcpButtonLayout = new QHBoxLayout();
    tcpSendButton = new QPushButton("发送");
    tcpCloseButton = new QPushButton("断开连接");
    tcpCloseButton->setEnabled(false);

    tcpButtonLayout->addWidget(tcpSendButton);
    tcpButtonLayout->addWidget(tcpCloseButton);
    tcpButtonLayout->addStretch();

    tcpSendLayout->addLayout(tcpButtonLayout);
    tcpLayout->addWidget(tcpSendGroup);

    // 添加到选项卡
    tabWidget->addTab(tcpTab, "TCP服务器 (端口:24)");

    // ==================== UDP界面 ====================
    udpTab = new QWidget();
    QVBoxLayout *udpLayout = new QVBoxLayout(udpTab);

    // UDP状态标签
    udpStatusLabel = new QLabel("UDP服务器状态: 正在启动...");
    udpStatusLabel->setStyleSheet(""); // 交给全局样式表控制
    udpLayout->addWidget(udpStatusLabel);

    // UDP接收区域
    QGroupBox *udpReceiveGroup = new QGroupBox("UDP数据接收");
    QVBoxLayout *udpReceiveLayout = new QVBoxLayout(udpReceiveGroup);
    udpReceiveText = new QTextEdit();
    udpReceiveText->setReadOnly(true);
    udpReceiveText->setPlaceholderText("UDP接收到的数据将显示在这里...");
    udpReceiveText->setFont(QFont("Consolas", 10)); // 日志更易读
    udpReceiveLayout->addWidget(udpReceiveText);
    udpLayout->addWidget(udpReceiveGroup);

    // UDP发送区域
    QGroupBox *udpSendGroup = new QGroupBox("UDP数据发送");
    QVBoxLayout *udpSendLayout = new QVBoxLayout(udpSendGroup);

    // 目标地址输入
    QHBoxLayout *udpTargetLayout = new QHBoxLayout();
    udpTargetLayout->addWidget(new QLabel("目标IP:"));
    udpTargetIp = new QLineEdit("127.0.0.1");
    udpTargetLayout->addWidget(udpTargetIp);

    udpTargetLayout->addWidget(new QLabel("端口:"));
    udpTargetPort = new QLineEdit("4660");
    udpTargetPort->setMaximumWidth(80);
    udpTargetLayout->addWidget(udpTargetPort);

    udpTargetLayout->addStretch();
    udpSendLayout->addLayout(udpTargetLayout);

    // 消息输入
    udpSendText = new QTextEdit();
    udpSendText->setMaximumHeight(60);
    udpSendText->setPlaceholderText("输入要发送的UDP消息...");
    udpSendText->setFont(QFont("Microsoft YaHei", 10));
    udpSendLayout->addWidget(udpSendText);

    // UDP按钮布局
    QHBoxLayout *udpButtonLayout = new QHBoxLayout();
    udpSendButton = new QPushButton("发送UDP");
    udpClearButton = new QPushButton("清空显示");

    udpButtonLayout->addWidget(udpSendButton);
    udpButtonLayout->addWidget(udpClearButton);
    udpButtonLayout->addStretch();

    udpSendLayout->addLayout(udpButtonLayout);
    udpLayout->addWidget(udpSendGroup);

    // 添加到选项卡
    tabWidget->addTab(udpTab, "UDP服务器 (端口:4660)");

    // ==================== 连接信号槽 ====================
    // TCP信号
    connect(tcpSendButton, &QPushButton::clicked, this, &serverWidget::onTcpSendClicked);
    connect(tcpCloseButton, &QPushButton::clicked, this, &serverWidget::onTcpCloseClicked);

    // UDP信号
    connect(udpSendButton, &QPushButton::clicked, this, &serverWidget::onUdpSendClicked);
    connect(udpClearButton, &QPushButton::clicked, this, &serverWidget::onUdpClearClicked);
}

void serverWidget::setupTcpServer()
{
    tcpServer = new QTcpServer(this);

    if (!tcpServer->listen(QHostAddress::Any, 24)) {
        tcpStatusLabel->setText("TCP服务器启动失败: " + tcpServer->errorString());
        tcpStatusLabel->setStyleSheet("QLabel { background-color: #ffebee; color: #c62828; padding: 5px; border: 1px solid #f44336; }");
        return;
    }

    tcpStatusLabel->setText("TCP服务器已启动 - 监听端口: 24 - 等待客户端连接...");
    tcpStatusLabel->setStyleSheet("QLabel { background-color: #e8f5e8; color: #2e7d32; padding: 5px; border: 1px solid #4caf50; }");

    connect(tcpServer, &QTcpServer::newConnection, this, &serverWidget::onTcpNewConnection);
}

void serverWidget::setupUdpServer()
{
    udpSocket = new QUdpSocket(this);

    if (!udpSocket->bind(4660)) {
        udpStatusLabel->setText("UDP服务器启动失败: " + udpSocket->errorString());
        udpStatusLabel->setStyleSheet("QLabel { background-color: #ffebee; color: #c62828; padding: 5px; border: 1px solid #f44336; }");
        return;
    }

    udpStatusLabel->setText("UDP服务器已启动 - 监听端口: 4660 - 等待数据包...");
    udpStatusLabel->setStyleSheet("QLabel { background-color: #f3e5f5; color: #7b1fa2; padding: 5px; border: 1px solid #9c27b0; }");

    connect(udpSocket, &QUdpSocket::readyRead, this, &serverWidget::onUdpReadyRead);
}

// ==================== TCP槽函数实现 ====================
void serverWidget::onTcpNewConnection()
{
    tcpSocket = tcpServer->nextPendingConnection();

    QString ip = tcpSocket->peerAddress().toString();
    quint16 port = tcpSocket->peerPort();
    QString info = QString("客户端连接成功 [%1:%2]").arg(ip).arg(port);

    tcpReceiveText->append("✅ " + info);
    tcpStatusLabel->setText("TCP服务器 - 客户端已连接: " + ip + ":" + QString::number(port));

    tcpCloseButton->setEnabled(true);

    connect(tcpSocket, &QTcpSocket::readyRead, this, &serverWidget::onTcpReadyRead);
    connect(tcpSocket, &QTcpSocket::disconnected, [=]() {
        tcpReceiveText->append("❌ 客户端断开连接");
        tcpStatusLabel->setText("TCP服务器 - 等待客户端连接...");
        tcpCloseButton->setEnabled(false);
        tcpSocket->deleteLater();
        tcpSocket = nullptr;
    });
}

void serverWidget::onTcpReadyRead()
{
    if (!tcpSocket) return;

    QByteArray data = tcpSocket->readAll();
    QString message = QString::fromUtf8(data);
    QString timestamp = QDateTime::currentDateTime().toString("hh:mm:ss");

    tcpReceiveText->append("[" + timestamp + "] 客户端: " + message);
}

void serverWidget::onTcpSendClicked()
{
    if (!tcpSocket) {
        tcpReceiveText->append("❌ 错误: 没有客户端连接");
        return;
    }

    QString message = tcpSendText->toPlainText().trimmed();
    if (message.isEmpty()) return;

    tcpSocket->write(message.toUtf8());

    QString timestamp = QDateTime::currentDateTime().toString("hh:mm:ss");
    tcpReceiveText->append("[" + timestamp + "] 服务器: " + message);

    tcpSendText->clear();
}

void serverWidget::onTcpCloseClicked()
{
    if (tcpSocket) {
        tcpSocket->disconnectFromHost();
        if (tcpSocket->state() != QAbstractSocket::UnconnectedState) {
            tcpSocket->waitForDisconnected(1000);
        }
        tcpSocket->close();
        tcpSocket = nullptr;
    }
    tcpCloseButton->setEnabled(false);
}

// ==================== UDP槽函数实现 ====================
// void serverWidget::onUdpReadyRead()
// {
//     while (udpSocket->hasPendingDatagrams()) {
//         QByteArray datagram;
//         datagram.resize(udpSocket->pendingDatagramSize());
//         QHostAddress sender;
//         quint16 senderPort;

//         qint64 size = udpSocket->readDatagram(datagram.data(), datagram.size(), &sender, &senderPort);

//         if (size > 0) {
//             QString timestamp = QDateTime::currentDateTime().toString("hh:mm:ss");
//             QString senderInfo = QString("%1:%2").arg(sender.toString()).arg(senderPort);

//             // 使用简单的分隔线
//             QString separator = QString().fill('-', 40);

//             udpReceiveText->append("[" + timestamp + "] UDP数据包");
//             udpReceiveText->append("来源: " + senderInfo);
//             udpReceiveText->append("大小: " + QString::number(size) + " 字节");

//             // 判断数据类型
//             bool isText = true;
//             for (char c : datagram) {
//                 if (c == 0 || (c < 32 && c != '\n' && c != '\r' && c != '\t')) {
//                     isText = false;
//                     break;
//                 }
//             }

//             if (isText && !datagram.trimmed().isEmpty()) {
//                 QString text = QString::fromUtf8(datagram).trimmed();
//                 udpReceiveText->append("内容: " + text);
//             } else {
//                 QString hex = datagram.toHex(' ').left(100);
//                 udpReceiveText->append("数据: " + hex + (size > 50 ? "..." : ""));
//             }
//             udpReceiveText->append(separator);

//             // 自动滚动
//             QTextCursor cursor = udpReceiveText->textCursor();
//             cursor.movePosition(QTextCursor::End);
//             udpReceiveText->setTextCursor(cursor);
//         }
//     }
// }

void serverWidget::onUdpSendClicked()
{
    QString message = udpSendText->toPlainText().trimmed();
    if (message.isEmpty()) return;

    QString ip = udpTargetIp->text().trimmed();
    QString portText = udpTargetPort->text().trimmed();

    if (ip.isEmpty() || portText.isEmpty()) {
        udpReceiveText->append("❌ 错误: 请输入目标IP和端口");
        return;
    }

    bool ok;
    quint16 port = portText.toUShort(&ok);
    if (!ok) {
        udpReceiveText->append("❌ 错误: 端口号无效");
        return;
    }

    QHostAddress targetAddress(ip);
    if (targetAddress.isNull()) {
        udpReceiveText->append("❌ 错误: IP地址无效");
        return;
    }

    qint64 size = udpSocket->writeDatagram(message.toUtf8(), targetAddress, port);

    if (size > 0) {
        QString timestamp = QDateTime::currentDateTime().toString("hh:mm:ss");
        udpReceiveText->append("📤 [" + timestamp + "] 发送到 " + ip + ":" + portText + " : " + message);
        udpSendText->clear();
    } else {
        udpReceiveText->append("❌ 发送失败");
    }
}

void serverWidget::onUdpClearClicked()
{
    udpReceiveText->clear();
}

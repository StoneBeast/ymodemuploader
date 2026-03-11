#include "ymodem.h"
#include <QFileInfo>
#include <QDebug>

YModem::YModem(QSerialPort *serialPort, QObject *parent)
    : QObject(parent)
    , m_serialPort(serialPort)
    , m_timer(new QTimer(this))
    , m_state(State::Idle)
    , m_fileSize(0)
    , m_bytesSent(0)
    , m_packetNumber(0)
    , m_retryCount(0)
    , m_useSTX(true)
{
    connect(m_serialPort, &QSerialPort::readyRead, this, &YModem::onReadyRead);
    connect(m_timer, &QTimer::timeout, this, &YModem::onTimeout);
    m_timer->setSingleShot(true);
}

YModem::~YModem()
{
    if (m_file.isOpen()) {
        m_file.close();
    }
}

bool YModem::sendFile(const QString &filePath)
{
    if (m_state != State::Idle)
    {
        emit transferFailed("传输正在进行中");
        return false;
    }

    // 重新连接（防止上次断开后没有连接）
    disconnect(m_serialPort, &QSerialPort::readyRead, this, &YModem::onReadyRead);
    connect(m_serialPort, &QSerialPort::readyRead, this, &YModem::onReadyRead);

    m_file.setFileName(filePath);
    if (!m_file.open(QIODevice::ReadOnly))
    {
        emit transferFailed("无法打开文件: " + filePath);
        return false;
    }

    m_fileSize = m_file.size();
    m_bytesSent = 0;
    m_packetNumber = 0;
    m_retryCount = 0;
    m_lastPacket.clear();  // 清空上次的包缓存

    emit statusMessage("等待接收端准备就绪...");
    setState(State::WaitingStart);
    m_timer->start(TIMEOUT_MS * 3); // 等待'C'的超时时间更长

    return true;
}

void YModem::cancelTransfer()
{
    if (m_state == State::Idle) {
        return;
    }

    // 发送取消命令
    QByteArray cancelCmd;
    cancelCmd.append(CAN);
    cancelCmd.append(CAN);
    m_serialPort->write(cancelCmd);
    m_serialPort->flush();

    emit statusMessage("传输已取消");
    resetTransfer();
}

void YModem::setState(State newState)
{
    m_state = newState;
}

void YModem::onReadyRead()
{
    m_buffer.append(m_serialPort->readAll());
    handleReceivedData(m_buffer);
}

void YModem::handleReceivedData(const QByteArray &data)
{
    for (int i = 0; i < data.size(); ++i) {
        quint8 byte = static_cast<quint8>(data[i]);

        /* 非空闲状态接收到CAN，退出发送流程 */
        if((m_state != State::Idle) && (byte == CAN)) {
            emit transferFailed("接收端取消传输");
            resetTransfer();
            m_buffer.clear();
            return;
        }

        switch (m_state) {
        case State::WaitingStart:   /* 等待下位机请求 */
            if (byte == CRC16) {
                m_timer->stop();
                m_retryCount = 0;
                emit statusMessage("开始发送文件头...");
                sendHeaderPacket();
                m_buffer.clear();
                setState(State::SendingHeader);
            }
            break;
            
        case State::SendingHeader:
            if (byte == ACK) {
                m_timer->stop();
                m_retryCount = 0;
                m_buffer.clear();
                // 头部ACK后，不做任何操作，等待'C'
            }
            else if (byte == CRC16) {
                m_timer->stop();
                m_retryCount = 0;
                emit statusMessage("开始发送第一包数据...");
                setState(State::SendingData);
                sendNextPacket();
                m_buffer.clear();
            }
            else if (byte == NAK) {
                m_timer->stop();
                emit statusMessage("文件头重传...");
                m_retryCount++;
                if (m_retryCount >= MAX_RETRIES) {
                    emit transferFailed("重传次数超过最大限制");
                    resetTransfer();
                } else {
                    // 重传头部包
                    retransmitCurrentPacket();
                }
                m_buffer.clear();
            }
            break;
            
        case State::SendingData:
            if (byte == ACK) {
                m_timer->stop();
                m_retryCount = 0;
                emit statusMessage("数据确认，发送下一包...");
                // ACK确认后，发送下一个包
                sendNextPacket();
                m_buffer.clear();
            }
            else if (byte == NAK) {
                m_timer->stop();
                emit statusMessage("数据包错误，重传当前包...");
                m_retryCount++;
                if (m_retryCount >= MAX_RETRIES) {
                    emit transferFailed("重传次数超过最大限制");
                    resetTransfer();
                } else {
                    // 重传当前包（不更新包序号，不读取新数据）
                    retransmitCurrentPacket();
                }
                m_buffer.clear();
            }
            break;
            
        case State::SendingEOT:
            if (byte == NAK) {
                // 第一次EOT后收到NAK，再发送一次EOT
                m_timer->stop();
                m_retryCount++;
                if (m_retryCount >= MAX_RETRIES) {
                    emit transferFailed("EOT重传次数超过最大限制");
                    resetTransfer();
                } else {
                    emit statusMessage("重发EOT...");
                    sendEOT();
                }
                m_buffer.clear();
            } else if (byte == ACK) {
                m_timer->stop();
                m_retryCount = 0;
                emit statusMessage("等待最终确认...");
                sendFinalPacket();
                m_buffer.clear();
            }
            break;
            
        case State::SendingFinalPacket:
            if (byte == ACK) {
                m_timer->stop();
                emit statusMessage("传输完成！"); 
                resetTransfer();
                m_buffer.clear();
                emit transferCompleted();
                return;
            }
            else if (byte == NAK) {
                m_timer->stop();
                m_retryCount++;
                if (m_retryCount >= MAX_RETRIES) {
                    emit transferFailed("最终包重传次数超过最大限制");
                    resetTransfer();
                } else {
                    emit statusMessage("重传最终包...");
                    retransmitCurrentPacket();
                }
                m_buffer.clear();
            }
            break;
            
        default:
            break;
        }
    }
}

void YModem::onTimeout()
{
    m_retryCount++;
    if (m_retryCount >= MAX_RETRIES) {
        emit transferFailed("超时：未收到响应");
        resetTransfer();
        return;
    }

    switch (m_state) {
    case State::WaitingStart:
        emit statusMessage("等待开始...");
        m_timer->start(TIMEOUT_MS * 3);
        break;

    case State::SendingHeader:
    case State::SendingData:
    case State::SendingFinalPacket:
        emit statusMessage(QString("重传数据包（超时 %1/%2）...").arg(m_retryCount).arg(MAX_RETRIES));
        retransmitCurrentPacket();
        break;

    case State::SendingEOT:
        emit statusMessage(QString("重发EOT（超时 %1/%2）...").arg(m_retryCount).arg(MAX_RETRIES));
        sendEOT();
        break;

    default:
        break;
    }
}

void YModem::sendHeaderPacket()
{
    QFileInfo fileInfo(m_file.fileName());
    QString fileName = fileInfo.fileName();
    
    // 构建头部包数据
    QByteArray headerData;
    headerData.resize(PACKET_SIZE_128); // YModem头部使用128字节包
    headerData.fill(static_cast<char>(CTRLZ));
    
    // 文件名（以null结尾）
    QByteArray fileNameBytes = fileName.toUtf8();
    int nameLen = qMin(fileNameBytes.size(), 100); // 预留空间给文件大小
    for (int i = 0; i < nameLen; ++i) {
        headerData[i] = fileNameBytes[i];
    }
    headerData[nameLen] = '\0';  // null终止符
    
    // 文件大小（ASCII格式，空格分隔）
    QString fileSizeStr = QString::number(m_fileSize);
    int offset = nameLen + 1;
    QByteArray fileSizeBytes = fileSizeStr.toUtf8();
    for (int i = 0; i < fileSizeBytes.size() && offset + i < PACKET_SIZE_128 - 1; ++i) {
        headerData[offset + i] = fileSizeBytes[i];
    }
    headerData[nameLen+1+fileSizeBytes.size()] = ' ';
    
    m_packetNumber = 0;
    
    // 保存当前包用于重传
    m_lastPacket = headerData;
    m_lastPacketSize = headerData.size();
    
    sendPacket(headerData);
}

void YModem::sendPacket(const QByteArray &data)
{
    QByteArray packet;
    
    // 数据包大小
    int packetSize = data.size();
    bool use1K = (packetSize == PACKET_SIZE);
    
    // 包头
    packet.append(use1K ? STX : SOH);
    packet.append(m_packetNumber);
    packet.append(static_cast<quint8>(0xFF - m_packetNumber));

    // 数据
    packet.append(data);
    
    // CRC16
    quint16 crc = calculateCRC16(data);
    packet.append(static_cast<quint8>(crc >> 8));
    packet.append(static_cast<quint8>(crc & 0xFF));
    
    // 发送
    m_serialPort->write(packet);
    m_serialPort->flush();
    
    m_timer->start(TIMEOUT_MS);
}

void YModem::sendNextPacket()
{
    // 检查是否已发送完所有数据
    if (m_bytesSent >= m_fileSize) {
        sendEOT();
        return;
    }
    
    // 读取数据
    int packetSize = m_useSTX ? PACKET_SIZE : PACKET_SIZE_128;
    QByteArray data = m_file.read(packetSize);
    
    if (data.isEmpty()) {
        sendEOT();
        return;
    }
    
    // 填充到完整包大小
    if (data.size() < packetSize) {
        int originalSize = data.size();
        data.resize(packetSize);
        // 填充剩余部分
        for (int i = originalSize; i < packetSize; ++i) {
            data[i] = static_cast<char>(CTRLZ);
        }
    }
    
    m_packetNumber++;
    m_bytesSent += data.size();
    
    // 保存当前包用于重传
    m_lastPacket = data;
    m_lastPacketSize = data.size();
    m_lastFilePos = m_file.pos();  // 保存文件位置
    
    // 更新进度
    int progress = static_cast<int>((m_bytesSent * 100) / m_fileSize);
    if(progress > 100)
        progress = 100;

    emit transferProgress(progress);
    emit statusMessage(QString("正在发送: %1% (包 %2)").arg(progress).arg(m_packetNumber));
    
    sendPacket(data);
}

void YModem::retransmitCurrentPacket()
{
    if (m_lastPacket.isEmpty()) {
        emit statusMessage("错误：没有可重传的数据包");
        return;
    }
    
    emit statusMessage(QString("重传包 %1...").arg(m_packetNumber));
    
    // 重发上一次的数据包（包序号不变）
    sendPacket(m_lastPacket);
}

void YModem::sendEOT()
{
    QByteArray eot;
    eot.append(EOT);
    m_serialPort->write(eot);
    m_serialPort->flush();
    
    setState(State::SendingEOT);
    m_timer->start(TIMEOUT_MS);
    emit statusMessage("发送传输结束标志...");
}

void YModem::sendFinalPacket()
{
    // 发送空的结束包
    QByteArray emptyData;
    emptyData.resize(PACKET_SIZE_128);
    emptyData.fill(static_cast<char>(0x00));
    
    m_packetNumber = 0;
    
    // 保存用于重传
    m_lastPacket = emptyData;
    m_lastPacketSize = emptyData.size();
    
    setState(State::SendingFinalPacket);
    sendPacket(emptyData);
}

quint16 YModem::calculateCRC16(const QByteArray &data)
{
    quint16 crc = 0;
    
    for (int i = 0; i < data.size(); ++i) {
        crc ^= (static_cast<quint16>(static_cast<quint8>(data[i])) << 8);
        
        for (int j = 0; j < 8; ++j) {
            if (crc & 0x8000) {
                crc = (crc << 1) ^ 0x1021;
            } else {
                crc = crc << 1;
            }
        }
    }
    
    return crc;
}

// 修改 resetTransfer，传输完成时断开监听
void YModem::resetTransfer()
{
    m_timer->stop();

    // 断开串口数据接收，防止app数据触发状态机
    disconnect(m_serialPort, &QSerialPort::readyRead, this, &YModem::onReadyRead);

    if (m_file.isOpen())
    {
        m_file.close();
    }

    emit transferProgress(0);

    setState(State::Idle);
    m_buffer.clear();
    m_lastPacket.clear();
    m_fileSize = 0;
    m_bytesSent = 0;
    m_packetNumber = 0;
    m_retryCount = 0;
}

// 新增：断开串口信号
void YModem::detachSerialPort()
{
    disconnect(m_serialPort, &QSerialPort::readyRead, this, &YModem::onReadyRead);
}

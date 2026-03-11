/*
 * @Author       : stoneBeast
 * @Date         : 2026-01-30 14:20:55
 * @Encoding     : UTF-8
 * @LastEditors  : stoneBeast
 * @LastEditTime : 2026-03-06 10:48:18
 * @Description  : 
 */
#ifndef YMODEM_H
#define YMODEM_H

#include <QObject>
#include <QSerialPort>
#include <QFile>
#include <QTimer>

class YModem : public QObject
{
    Q_OBJECT

public:
    explicit YModem(QSerialPort *serialPort, QObject *parent = nullptr);
    ~YModem();

    // 开始发送文件
    bool sendFile(const QString &filePath);
    
    // 取消传输
    void cancelTransfer();

signals:
    void transferProgress(int percentage);
    void transferCompleted();
    void transferFailed(const QString &error);
    void statusMessage(const QString &message);

private slots:
    void onReadyRead();
    void onTimeout();

private:
    // YModem协议常量
    static constexpr quint8 SOH = 0x01;  // 128字节数据包
    static constexpr quint8 STX = 0x02;  // 1024字节数据包
    static constexpr quint8 EOT = 0x04;  // 传输结束
    static constexpr quint8 ACK = 0x06;  // 确认
    static constexpr quint8 NAK = 0x15;  // 重传请求
    static constexpr quint8 CAN = 0x18;  // 取消传输
    static constexpr quint8 CTRLZ = 0x1A; // 填充字符
    static constexpr quint8 CRC16 = 0x43; // 'C' CRC16模式

    static constexpr int PACKET_SIZE = 1024;
    static constexpr int PACKET_SIZE_128 = 128;
    static constexpr int TIMEOUT_MS = 10000;
    static constexpr int MAX_RETRIES = 10;

    enum class State {
        Idle,
        WaitingStart,
        SendingHeader,
        SendingData,
        SendingEOT,
        SendingFinalPacket,
        Completed,
        Failed
    };

    QSerialPort *m_serialPort;
    QFile m_file;
    QTimer *m_timer;
    
    State m_state;
    QByteArray m_buffer;
    qint64 m_fileSize;
    qint64 m_bytesSent;
    quint8 m_packetNumber;
    int m_retryCount;
    bool m_useSTX;  // true使用1024字节包，false使用128字节包
    
    // 用于重传的缓存
    QByteArray m_lastPacket;     // 上一次发送的数据包
    int m_lastPacketSize;        // 上一次数据包大小
    qint64 m_lastFilePos;        // 上一次文件位置
    
    // 辅助函数
    void setState(State newState);
    void sendPacket(const QByteArray &data);
    void sendNextPacket();
    void sendHeaderPacket();
    void sendEOT();
    void sendFinalPacket();
    void retransmitCurrentPacket();  // 新增：重传当前包
    quint16 calculateCRC16(const QByteArray &data);
    void resetTransfer();
    void handleReceivedData(const QByteArray &data);
    // 断开串口监听（传输完成后由外部调用，或内部完成时自动调用）
    void detachSerialPort();
};

#endif // YMODEM_H

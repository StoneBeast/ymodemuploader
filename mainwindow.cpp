#include "mainwindow.h"
#include "./ui_mainwindow.h"
#include <QFileDialog>
#include <QMessageBox>
#include <QDateTime>
#include <QFileInfo>

MainWindow::MainWindow(QWidget *parent)
    : QMainWindow(parent)
    , ui(new Ui::MainWindow)
    , m_serialPort(new QSerialPort(this))
    , m_ymodem(nullptr)
{
    ui->setupUi(this);
    
    // 初始化YModem
    m_ymodem = new YModem(m_serialPort, this);
    
    // 连接信号槽
    connect(ui->btnRefreshPorts, &QPushButton::clicked, this, &MainWindow::onRefreshPortsClicked);
    connect(ui->btnOpenPort, &QPushButton::clicked, this, &MainWindow::onOpenPortClicked);
    connect(ui->btnSelectFile, &QPushButton::clicked, this, &MainWindow::onSelectFileClicked);
    connect(ui->btnStartTransfer, &QPushButton::clicked, this, &MainWindow::onStartTransferClicked);
    connect(ui->btnCancelTransfer, &QPushButton::clicked, this, &MainWindow::onCancelTransferClicked);
    
    connect(m_ymodem, &YModem::transferProgress, this, &MainWindow::onTransferProgress);
    connect(m_ymodem, &YModem::transferCompleted, this, &MainWindow::onTransferCompleted);
    connect(m_ymodem, &YModem::transferFailed, this, &MainWindow::onTransferFailed);
    connect(m_ymodem, &YModem::statusMessage, this, &MainWindow::onStatusMessage);
    
    // 初始化波特率下拉框
    QStringList baudRates = {"9600", "19200", "38400", "57600", "115200", "230400", "460800", "921600"};
    ui->comboBaudRate->addItems(baudRates);
    ui->comboBaudRate->setCurrentText("115200");
    
    // 初始化数据位下拉框
    ui->comboDataBits->addItems({"5", "6", "7", "8"});
    ui->comboDataBits->setCurrentText("8");
    
    // 初始化校验位下拉框
    ui->comboParity->addItem("None", QSerialPort::NoParity);
    ui->comboParity->addItem("Even", QSerialPort::EvenParity);
    ui->comboParity->addItem("Odd", QSerialPort::OddParity);
    ui->comboParity->addItem("Space", QSerialPort::SpaceParity);
    ui->comboParity->addItem("Mark", QSerialPort::MarkParity);
    
    // 初始化停止位下拉框
    ui->comboStopBits->addItem("1", QSerialPort::OneStop);
    ui->comboStopBits->addItem("1.5", QSerialPort::OneAndHalfStop);
    ui->comboStopBits->addItem("2", QSerialPort::TwoStop);
    
    // 初始化流控制下拉框
    ui->comboFlowControl->addItem("None", QSerialPort::NoFlowControl);
    ui->comboFlowControl->addItem("Hardware", QSerialPort::HardwareControl);
    ui->comboFlowControl->addItem("Software", QSerialPort::SoftwareControl);
    
    // 刷新串口列表
    updatePortList();
    updateUI();
}

MainWindow::~MainWindow()
{
    if (m_serialPort->isOpen()) {
        m_serialPort->close();
    }
    delete ui;
}

void MainWindow::updatePortList()
{
    ui->comboPort->clear();
    const auto ports = QSerialPortInfo::availablePorts();
    for (const QSerialPortInfo &info : ports) {
        QString portInfo = info.portName();
        if (!info.description().isEmpty()) {
            portInfo += " - " + info.description();
        }
        ui->comboPort->addItem(portInfo, info.portName());
    }
    
    if (ui->comboPort->count() == 0) {
        appendLog("未找到可用串口");
    }
}

void MainWindow::onRefreshPortsClicked()
{
    updatePortList();
    appendLog("已刷新串口列表");
}

void MainWindow::onOpenPortClicked()
{
    if (m_serialPort->isOpen()) {
        m_serialPort->close();
        ui->btnOpenPort->setText("打开串口");
        appendLog("串口已关闭");
    } else {
        if (ui->comboPort->count() == 0) {
            QMessageBox::warning(this, "错误", "没有可用的串口");
            return;
        }
        
        QString portName = ui->comboPort->currentData().toString();
        m_serialPort->setPortName(portName);
        m_serialPort->setBaudRate(ui->comboBaudRate->currentText().toInt());
        m_serialPort->setDataBits(static_cast<QSerialPort::DataBits>(ui->comboDataBits->currentText().toInt()));
        m_serialPort->setParity(static_cast<QSerialPort::Parity>(ui->comboParity->currentData().toInt()));
        m_serialPort->setStopBits(static_cast<QSerialPort::StopBits>(ui->comboStopBits->currentData().toInt()));
        m_serialPort->setFlowControl(static_cast<QSerialPort::FlowControl>(ui->comboFlowControl->currentData().toInt()));
        
        if (m_serialPort->open(QIODevice::ReadWrite)) {
            ui->btnOpenPort->setText("关闭串口");
            appendLog(QString("串口已打开: %1 @ %2").arg(portName).arg(ui->comboBaudRate->currentText()));
        } else {
            QMessageBox::critical(this, "错误", "无法打开串口: " + m_serialPort->errorString());
            appendLog("打开串口失败: " + m_serialPort->errorString());
        }
    }
    
    updateUI();
}

void MainWindow::onSelectFileClicked()
{
    QString fileName = QFileDialog::getOpenFileName(this, 
                                                     "选择固件文件", 
                                                     "", 
                                                     "Binary Files (*.bin);;All Files (*)");
    if (!fileName.isEmpty()) {
        m_selectedFilePath = fileName;
        QFileInfo fileInfo(fileName);
        ui->lineEditFile->setText(fileName);
        updateUI();
        appendLog(QString("已选择文件: %1 (大小: %2 字节)")
                  .arg(fileInfo.fileName())
                  .arg(fileInfo.size()));
    }
}

void MainWindow::onStartTransferClicked()
{
    if (!m_serialPort->isOpen()) {
        QMessageBox::warning(this, "错误", "请先打开串口");
        return;
    }
    
    if (m_selectedFilePath.isEmpty()) {
        QMessageBox::warning(this, "错误", "请先选择固件文件");
        return;
    }
    
    appendLog("==================== 开始传输 ====================");
    ui->progressBar->setValue(0);
    
    if (m_ymodem->sendFile(m_selectedFilePath)) {
        updateUI();
    }
}

void MainWindow::onCancelTransferClicked()
{
    m_ymodem->cancelTransfer();
    updateUI();
}

void MainWindow::onTransferProgress(int percentage)
{
    if (percentage >= 100)
        percentage = 100;
    ui->progressBar->setValue(percentage);
}

void MainWindow::onTransferCompleted()
{
    appendLog("==================== 传输成功 ====================");
    QMessageBox::information(this, "成功", "固件传输完成！");
    updateUI();
}

void MainWindow::onTransferFailed(const QString &error)
{
    appendLog("传输失败: " + error);
    QMessageBox::critical(this, "错误", "传输失败: " + error);
    updateUI();
}

void MainWindow::onStatusMessage(const QString &message)
{
    appendLog(message);
}

void MainWindow::appendLog(const QString &message)
{
    QString timestamp = QDateTime::currentDateTime().toString("yyyy-MM-dd HH:mm:ss");
    ui->textLog->append(QString("[%1] %2").arg(timestamp).arg(message));
}

void MainWindow::updateUI()
{
    bool portOpen = m_serialPort->isOpen();
    bool hasFile = !m_selectedFilePath.isEmpty();
    
    // 串口设置只在关闭时可编辑
    ui->comboPort->setEnabled(!portOpen);
    ui->comboBaudRate->setEnabled(!portOpen);
    ui->comboDataBits->setEnabled(!portOpen);
    ui->comboParity->setEnabled(!portOpen);
    ui->comboStopBits->setEnabled(!portOpen);
    ui->comboFlowControl->setEnabled(!portOpen);
    ui->btnRefreshPorts->setEnabled(!portOpen);
    
    // 传输按钮状态
    ui->btnStartTransfer->setEnabled(portOpen && hasFile);
    ui->btnCancelTransfer->setEnabled(portOpen);
}

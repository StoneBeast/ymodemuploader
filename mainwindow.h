#ifndef MAINWINDOW_H
#define MAINWINDOW_H

#include <QMainWindow>
#include <QSerialPort>
#include <QSerialPortInfo>
#include "ymodem.h"

QT_BEGIN_NAMESPACE
namespace Ui { class MainWindow; }
QT_END_NAMESPACE

class MainWindow : public QMainWindow
{
    Q_OBJECT

public:
    MainWindow(QWidget *parent = nullptr);
    ~MainWindow();

private slots:
    void onRefreshPortsClicked();
    void onOpenPortClicked();
    void onSelectFileClicked();
    void onStartTransferClicked();
    void onCancelTransferClicked();
    
    void onTransferProgress(int percentage);
    void onTransferCompleted();
    void onTransferFailed(const QString &error);
    void onStatusMessage(const QString &message);

private:
    Ui::MainWindow *ui;
    QSerialPort *m_serialPort;
    YModem *m_ymodem;
    QString m_selectedFilePath;
    
    void updatePortList();
    void appendLog(const QString &message);
    void updateUI();
};

#endif // MAINWINDOW_H

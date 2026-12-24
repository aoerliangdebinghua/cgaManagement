#ifndef CGAHUB_H
#define CGAHUB_H

#include <QObject>
#include <QHash>
#include <QQueue>
#include <QVector>
#include <QJsonObject>
#include <QByteArray>
#include <QNetworkAccessManager>
#include <QTimer>
#include <QPointer>
#include <QElapsedTimer>
#include "cgadata.h"

class QNetworkReply;

// ------------------------------------------------------------------
// CgaHub：扫端口 + 读状态 + 下发命令，全部走本地 HTTP（127.0.0.1）
// ------------------------------------------------------------------
class CgaHub : public QObject
{
    Q_OBJECT
public:
    explicit CgaHub(QObject *parent = 0);

    const QHash<int, Instance> &instances() const { return m_inst; }
    Instance instanceByPort(int port) const;

    void fullScan();        // 扫 14396 ~ 15395
    void refreshKnown();    // 只刷已知端口
    void refreshPorts(const QList<int> &ports);   // 直接读指定端口（启动时先用上次的端口）
    void diagnose(int port);                      // 自检：TCP 能否连 + HTTP 返回码和内容
    void scanRange(int from, int to);             // 只探指定一小段端口（比如刚拉起的 CGA）
    void setSkipPort(int port) { m_skipPort = port; }   // 跳过自家网页服务的端口（否则会把它当实例）
    void dropPort(int port);                      // 从列表里直接删掉某个端口

    // action: load / start / stop / restart
    void enqueueActions(const QVector<int> &ports, const QString &action, const QJsonObject &payload);
    // 改帐号/线号/登出
    void enqueueSetAccount(const QVector<int> &ports, const QJsonObject &payload);
    // 把「自动重启 / 静止重启 / 静止秒数」写回 CGA 脚本页（复用 /cga/ScriptAction 的 load）
    void enqueueScriptOptions(const QVector<int> &ports, int autorestart,
                              bool freezestop, int freezeduration);

signals:
    void listChanged();
    void actionDone(int port, bool ok, const QString &msg);
    void logLine(const QString &text);

private slots:
    void onReplyFinished(QNetworkReply *reply);
    void pumpScan();
    void pumpAction();

private:
    struct ActItem
    {
        int port = 0;
        QString action;
        QJsonObject payload;
    };

    QNetworkReply *startGet(int port, const QString &path, const QString &kind);
    QNetworkReply *startPost(int port, const QString &path, const QString &kind,
                             const QJsonObject &body);
    void probe(int port, bool fallback);
    void noteFail(int port);   // 读失败：标记离线，连续多次才移除
    void onReadyRead();
    void finishOne();

    QNetworkAccessManager m_nam;
    QHash<int, Instance> m_inst;
    QHash<int, int> m_failCount;      // 连续失败次数，>=3 才从列表移除
    QHash<QNetworkReply *, QByteArray> m_buf;   // 边收边攒，超时/被中断也能拿到已到字节

    QQueue<int> m_scanPorts;
    int m_scanGen = 0;         // 扫描轮次号，防止上一轮的兜底定时器误触发
    bool m_logScanEnd = false; // 只有全量扫描结束才打「扫描完成」，日常刷新不打（避免刷屏）
    int m_skipPort = 0;
    int m_scanActive = 0;
    int m_pending = 0;
    bool m_emitted = true;

    QQueue<ActItem> m_acts;
    bool m_actBusy = false;
    QTimer m_actGap;
    QElapsedTimer m_emitTimer;   // 扫描过程中边扫边刷新界面（节流）
};

#endif // CGAHUB_H

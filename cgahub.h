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
    void nextTcpProbe();       // 全量扫描第一阶段：只用 QTcpSocket 探端口，不开 HTTP 线程
    void startHttpStage();
    void noteFail(int port);   // 读失败：标记离线，连续多次才移除     // 第二阶段：只对已开的端口发 HTTP
    void onReadyRead();
    void finishOne();

    QNetworkAccessManager m_nam;
    QHash<int, Instance> m_inst;
    QHash<int, int> m_failCount;      // 连续失败次数，>=3 才从列表移除
    QHash<QNetworkReply *, QByteArray> m_buf;   // 边收边攒，超时/被中断也能拿到已到字节

    QQueue<int> m_scanPorts;
    QList<int> m_openPorts;    // TCP 阶段探到有服务在听的端口
    int m_sockPending = 0;     // 在连的 socket 数
    int m_tcpTotal = 0;        // 本轮要探的端口总数（进度日志用）
    int m_tcpDone = 0;
    bool m_inTcp = false;      // 正在 TCP 阶段
    bool m_logScanEnd = false; // 只有全量扫描结束才打「扫描完成」，日常刷新不打（避免刷屏）
    int m_scanActive = 0;
    int m_pending = 0;
    bool m_emitted = true;

    QQueue<ActItem> m_acts;
    bool m_actBusy = false;
    QTimer m_actGap;
};

#endif // CGAHUB_H

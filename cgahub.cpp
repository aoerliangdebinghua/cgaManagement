#include "cgahub.h"

#include <QNetworkReply>
#include <QTcpSocket>
#include <QNetworkRequest>
#include <QUrl>
#include <QJsonDocument>
#include <QJsonArray>
#include <QFileInfo>
#include <QVariant>

static const int kPortMin = 14396;
static const int kPortMax = 15395;
static const int kParallel = 32;
static const int kSockParallel = 96;

CgaHub::CgaHub(QObject *parent)
    : QObject(parent)
{
    m_actGap.setSingleShot(true);
    m_actGap.setInterval(260);
    connect(&m_actGap, &QTimer::timeout, this, &CgaHub::pumpAction);
    connect(&m_nam, &QNetworkAccessManager::finished, this, &CgaHub::onReplyFinished);
}

Instance CgaHub::instanceByPort(int port) const
{
    return m_inst.value(port);
}

QNetworkReply *CgaHub::startGet(int port, const QString &path, const QString &kind)
{
    QUrl url;
    url.setScheme(QStringLiteral("http"));
    url.setHost(QStringLiteral("127.0.0.1"));
    url.setPort(port);
    url.setPath(path);

    QNetworkRequest req(url);
    req.setHeader(QNetworkRequest::ContentTypeHeader, QStringLiteral("application/json"));
    req.setAttribute(QNetworkRequest::CacheLoadControlAttribute,
                     QNetworkRequest::AlwaysNetwork);
    // 强制短连接：有的简易 HTTP 服务不回 Content-Length 也不主动关连接，
    // 客户端会一直等不到 finished，导致「读不到实例」
    req.setRawHeader("Connection", "close");

    QNetworkReply *reply = m_nam.get(req);
    reply->setProperty("port", port);
    reply->setProperty("kind", kind);
    m_buf.insert(reply, QByteArray());
    connect(reply, &QNetworkReply::readyRead, this, &CgaHub::onReadyRead);

    QTimer *tm = new QTimer(reply);
    tm->setSingleShot(true);
    connect(tm, &QTimer::timeout, reply, &QNetworkReply::abort);
    // CGA 的 GetStatus 要读游戏内存，多开或机器卡时 2 秒不够，会被当成「读不到」
    tm->start(kind == QStringLiteral("proc") ? 2500 : 5000);
    return reply;
}

QNetworkReply *CgaHub::startPost(int port, const QString &path, const QString &kind,
                                 const QJsonObject &body)
{
    QUrl url;
    url.setScheme(QStringLiteral("http"));
    url.setHost(QStringLiteral("127.0.0.1"));
    url.setPort(port);
    url.setPath(path);

    QNetworkRequest req(url);
    req.setHeader(QNetworkRequest::ContentTypeHeader, QStringLiteral("application/json"));

    QNetworkReply *reply = m_nam.post(req, QJsonDocument(body).toJson(QJsonDocument::Compact));
    reply->setProperty("port", port);
    reply->setProperty("kind", kind);
    m_buf.insert(reply, QByteArray());
    connect(reply, &QNetworkReply::readyRead, this, &CgaHub::onReadyRead);

    QTimer *tm = new QTimer(reply);
    tm->setSingleShot(true);
    connect(tm, &QTimer::timeout, reply, &QNetworkReply::abort);
    tm->start(6000);
    return reply;
}

void CgaHub::probe(int port, bool fallback)
{
    startGet(port, fallback ? QStringLiteral("/cga/GetGameProcInfo")
                            : QStringLiteral("/cga/GetStatus"),
             fallback ? QStringLiteral("proc") : QStringLiteral("status"));
}

void CgaHub::fullScan()
{
    if (m_inTcp || !m_scanPorts.isEmpty() || m_pending > 0 || m_sockPending > 0)
        return;

    m_scanPorts.clear();
    for (int p = kPortMin; p <= kPortMax; ++p)
    {
        // 已经认识的端口交给日常刷新，全量扫描只找「还没发现」的，
        // 免得每 60 秒拿一次 TCP 去连接正在跑的 CGA
        if (!m_inst.contains(p))
            m_scanPorts.enqueue(p);
    }

    m_openPorts.clear();
    m_emitted = false;
    m_logScanEnd = true;
    m_inTcp = true;
    m_tcpTotal = m_scanPorts.size();
    m_tcpDone = 0;
    emit logLine(QStringLiteral("开始全量扫描 %1 ~ %2（跳过已知 %3 个，先探端口，再读状态）")
                     .arg(kPortMin).arg(kPortMax).arg(m_inst.size()));
    nextTcpProbe();
}

// 第一阶段：QTcpSocket 只连不发数据，连上就记下端口并立刻断开。
// 这样 1000 个端口不会各自起一条 HTTP 线程，扫描时间从几十秒降到一两秒。
void CgaHub::nextTcpProbe()
{
    while (!m_scanPorts.isEmpty() && m_sockPending < kSockParallel)
    {
        const int port = m_scanPorts.dequeue();
        ++m_sockPending;
        ++m_tcpDone;

        QTcpSocket *s = new QTcpSocket(this);
        s->setProperty("port", port);
        s->setProperty("done", false);

        connect(s, &QTcpSocket::connected, this, [this, s]() {
            if (!s->property("done").toBool())
            {
                s->setProperty("done", true);
                m_openPorts.append(s->property("port").toInt());
                s->disconnectFromHost();   // 优雅断开，不发 RST
                s->deleteLater();
                --m_sockPending;
                nextTcpProbe();
            }
        });
        connect(s, &QTcpSocket::errorOccurred, this, [this, s](QAbstractSocket::SocketError) {
            if (!s->property("done").toBool())
            {
                s->setProperty("done", true);
                s->deleteLater();
                --m_sockPending;
                nextTcpProbe();
            }
        });

        // 400ms 连不上就当没开（本机端口，正常要么立刻连上要么立刻被拒）
        QTimer::singleShot(600, s, [s]() {
            if (!s->property("done").toBool() && s->state() != QAbstractSocket::ConnectedState)
                s->abort();
        });

        s->connectToHost(QStringLiteral("127.0.0.1"), static_cast<quint16>(port));
    }

    if (!m_scanPorts.isEmpty() || m_sockPending > 0)
    {
        if (m_tcpDone > 0 && m_tcpDone % 250 == 0 && m_tcpDone < m_tcpTotal)
            emit logLine(QStringLiteral("已探端口 %1 / %2，发现 %3 个在听")
                             .arg(m_tcpDone).arg(m_tcpTotal).arg(m_openPorts.size()));
        return;
    }

    startHttpStage();
}

// 第二阶段：只对第一阶段连上的端口读状态
void CgaHub::startHttpStage()
{
    m_inTcp = false;
    m_tcpDone = 0;

    if (m_openPorts.isEmpty())
    {
        m_emitted = true;
        emit listChanged();
        emit logLine(QStringLiteral("扫描完成：0 个实例（%1 个端口都没有服务在听）").arg(m_tcpTotal));
        return;
    }

    emit logLine(QStringLiteral("端口探测完成：%1 个在听，开始读状态").arg(m_openPorts.size()));

    for (int i = 0; i < m_openPorts.size(); ++i)
    {
        ++m_pending;
        m_emitted = false;
        probe(m_openPorts.at(i), false);
    }
    m_openPorts.clear();
}

void CgaHub::refreshKnown()
{
    if (!m_scanPorts.isEmpty() || m_pending > 0)
        return;      // 正在扫，别叠加

    const QList<int> ports = m_inst.keys();
    if (ports.isEmpty())
        return;

    for (int i = 0; i < ports.size(); ++i)
        m_scanPorts.enqueue(ports.at(i));

    m_emitted = false;
    m_logScanEnd = false;   // 日常刷新：只更新界面，不写「扫描完成」
    pumpScan();
}

void CgaHub::pumpScan()
{
    while (!m_scanPorts.isEmpty() && m_pending < kParallel)
    {
        const int port = m_scanPorts.dequeue();
        ++m_pending;
        m_emitted = false;
        probe(port, false);
    }
}

void CgaHub::finishOne()
{
    if (m_pending > 0)
        --m_pending;

    if (m_pending == 0 && m_scanPorts.isEmpty())
    {
        if (!m_emitted)
        {
            m_emitted = true;
            emit listChanged();
            if (m_logScanEnd)
            {
                m_logScanEnd = false;
                emit logLine(QStringLiteral("扫描完成：%1 个实例").arg(m_inst.size()));
            }
        }
        return;
    }
    pumpScan();
}

void CgaHub::onReadyRead()
{
    QNetworkReply *reply = qobject_cast<QNetworkReply *>(sender());
    if (!reply || !m_buf.contains(reply))
        return;
    m_buf[reply].append(reply->readAll());
}

void CgaHub::onReplyFinished(QNetworkReply *reply)
{
    const int port = reply->property("port").toInt();
    const QString kind = reply->property("kind").toString();
    const bool ok = (reply->error() == QNetworkReply::NoError);
    QByteArray body = m_buf.take(reply);
    if (body.isEmpty() && ok)
        body = reply->readAll();
    reply->deleteLater();

    // ---------------- 命令回执 ----------------
    if (kind == QStringLiteral("action") || kind == QStringLiteral("setaccount"))
    {
        bool good = false;
        QString msg;

        const QJsonObject o = QJsonDocument::fromJson(body).object();
        if (ok && o.contains(QStringLiteral("errcode")))
        {
            const int ec = o.value(QStringLiteral("errcode")).toInt();
            good = (ec == 0);
            msg = o.value(QStringLiteral("errmsg")).toString();
            if (msg.isEmpty())
                msg = good ? QStringLiteral("成功") : QStringLiteral("errcode=%1").arg(ec);
        }
        else
        {
            msg = ok ? QStringLiteral("返回不是 JSON") : reply->errorString();
        }

        emit actionDone(port, good, msg);

        m_actBusy = false;
        m_actGap.start();
        return;
    }

    // ---------------- 旧版接口 ----------------
    if (kind == QStringLiteral("proc"))
    {
        const QVariant code = reply->attribute(QNetworkRequest::HttpStatusCodeAttribute);
        const bool hasHttp = ok || code.isValid();

        if (hasHttp)
        {
            Instance inst;
            inst.guiport = port;
            inst.online = true;
            inst.legacy = true;
            inst.phase = QStringLiteral("旧版接口");
            const QJsonObject o = QJsonDocument::fromJson(body).object();
            inst.pid = o.value(QStringLiteral("pid")).toInt();
            inst.attached = o.value(QStringLiteral("attached")).toBool();
            m_inst.insert(port, inst);
            m_failCount.remove(port);
        }
        else
        {
            noteFail(port);
        }
        finishOne();
        return;
    }

    // ---------------- 状态 ----------------
    const QJsonDocument doc = QJsonDocument::fromJson(body);
    if (doc.isObject() && doc.object().contains(QStringLiteral("errcode")))
    {
        m_inst.insert(port, parseInstance(port, doc.object()));
        m_failCount.remove(port);
        finishOne();
        return;
    }

    // 只有真的收到过东西才记日志，避免扫 1000 个空端口刷屏
    if (!body.isEmpty())
    {
        emit logLine(QStringLiteral("%1 有响应但不是能解析的 JSON（%2）：%3")
                         .arg(port)
                         .arg(reply->errorString())
                         .arg(QString::fromUtf8(body.left(80))));
    }

    // 只有服务器真的回了 HTTP（比如 404）才去试旧接口；
    // 连都连不上的端口直接放弃，省掉一次必然失败的超时等待
    const QVariant code = reply->attribute(QNetworkRequest::HttpStatusCodeAttribute);
    if (code.isValid())
    {
        probe(port, true);
        return;
    }

    const int n = m_failCount.value(port) + 1;
    if (n == 1 || n == 4 || n == 8)
        emit logLine(QStringLiteral("%1 读不到状态（第 %2 次）：%3")
                         .arg(port).arg(n).arg(reply->errorString()));
    noteFail(port);
    finishOne();
}

// 一次读不到不要紧：保留实例、标记离线，连着失败很多次才从列表里删掉。
// （以前 3 次就删，刷新一快就把整张表清空了）
void CgaHub::noteFail(int port)
{
    const int n = m_failCount.value(port) + 1;
    m_failCount.insert(port, n);

    QHash<int, Instance>::iterator it = m_inst.find(port);
    if (it != m_inst.end())
    {
        it.value().online = false;
        it.value().phase = QStringLiteral("读取失败 %1 次").arg(n);
        it.value().ingame = false;
    }

    if (n >= 12)
    {
        m_inst.remove(port);
        m_failCount.remove(port);
    }
}

void CgaHub::enqueueActions(const QVector<int> &ports, const QString &action,
                            const QJsonObject &payload)
{
    if (ports.isEmpty())
        return;

    for (int i = 0; i < ports.size(); ++i)
    {
        ActItem it;
        it.port = ports.at(i);
        it.action = action;
        it.payload = payload;
        m_acts.enqueue(it);
    }
    emit logLine(QStringLiteral("下发「%1」→ %2 个实例").arg(action).arg(ports.size()));
    pumpAction();
}

void CgaHub::enqueueScriptOptions(const QVector<int> &ports, int autorestart,
                                  bool freezestop, int freezeduration)
{
    if (ports.isEmpty())
        return;

    QJsonObject p;
    p.insert(QStringLiteral("autorestart"), autorestart);
    p.insert(QStringLiteral("freezestop"), freezestop);
    p.insert(QStringLiteral("freezeduration"), freezeduration);
    // CGA 旧版本读的是 scriptfreezeduration 这个键（它自己写错了），两个都发
    p.insert(QStringLiteral("scriptfreezeduration"), freezeduration);

    for (int i = 0; i < ports.size(); ++i)
    {
        ActItem it;
        it.port = ports.at(i);
        it.action = QStringLiteral("load");   // 只写界面选项，不动进程
        it.payload = p;
        m_acts.enqueue(it);
    }
    emit logLine(QStringLiteral("写回脚本选项 → %1 个实例").arg(ports.size()));
    pumpAction();
}

void CgaHub::enqueueSetAccount(const QVector<int> &ports, const QJsonObject &payload)
{
    if (ports.isEmpty())
        return;

    for (int i = 0; i < ports.size(); ++i)
    {
        ActItem it;
        it.port = ports.at(i);
        it.action = QStringLiteral("setaccount");
        it.payload = payload;
        m_acts.enqueue(it);
    }
    emit logLine(QStringLiteral("下发「改帐号/线号」→ %1 个实例").arg(ports.size()));
    pumpAction();
}

void CgaHub::pumpAction()
{
    if (m_actBusy || m_acts.isEmpty())
        return;

    const ActItem it = m_acts.dequeue();
    m_actBusy = true;

    if (it.action == QStringLiteral("setaccount"))
    {
        startPost(it.port, QStringLiteral("/cga/SetAccount"),
                  QStringLiteral("setaccount"), it.payload);
    }
    else
    {
        QJsonObject body = it.payload;
        body.insert(QStringLiteral("action"), it.action);
        startPost(it.port, QStringLiteral("/cga/ScriptAction"),
                  QStringLiteral("action"), body);
    }
}

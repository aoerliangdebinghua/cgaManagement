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
static const int kSockParallel = 48;

CgaHub::CgaHub(QObject *parent)
    : QObject(parent)
{
    m_actGap.setSingleShot(true);
    m_actGap.setInterval(260);
    connect(&m_actGap, &QTimer::timeout, this, &CgaHub::pumpAction);
    connect(&m_nam, &QNetworkAccessManager::finished, this, &CgaHub::onReplyFinished);
}

void CgaHub::dropPort(int port)
{
    if (m_inst.remove(port) > 0)
    {
        m_failCount.remove(port);
        emit listChanged();
    }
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
    // 日常刷新给足 5 秒（真 CGA 读内存慢）；全量扫描里的「找端口」只等 2 秒，
    // 免得一堆不回包的端口把扫描拖到几十秒
    int ms = 5000;
    if (kind == QStringLiteral("proc"))
        ms = 2500;
    else if (kind == QStringLiteral("scan"))
        ms = 2000;
    tm->start(ms);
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
    // 注意：这里只发 HTTP，不再先做 TCP 探活。
    // 探活虽然快，但在 Windows 上遇到丢包的端口时会出现「连不上也不报错」，
    // 计数减不回去，整轮扫描就永远结束不了（日志只显示「开始全量扫描」）。
    if (!m_scanPorts.isEmpty() || m_pending > 0)
        return;

    m_scanPorts.clear();
    for (int p = kPortMin; p <= kPortMax; ++p)
    {
        // 已经认识的端口交给日常刷新，全量扫描只找「还没发现」的
        if (p == m_skipPort)
            continue;          // 自家网页服务的端口，别当 CGA 探
        if (!m_inst.contains(p))
            m_scanPorts.enqueue(p);
    }

    m_emitted = false;
    m_logScanEnd = true;
    const int total = m_scanPorts.size();

    emit logLine(QStringLiteral("开始全量扫描 %1 ~ %2（跳过已知 %3 个，待探 %4 个）")
                     .arg(kPortMin).arg(kPortMax).arg(m_inst.size()).arg(total));

    if (total == 0)
    {
        m_emitted = true;
        emit listChanged();
        emit logLine(QStringLiteral("扫描完成：%1 个实例（没有新端口要探）").arg(m_inst.size()));
        m_logScanEnd = false;
        return;
    }

    // 兜底：40 秒还没扫完就强制收尾，界面先出结果，绝不卡死在「正在扫描」
    const int gen = ++m_scanGen;
    QTimer::singleShot(40000, this, [this, gen]() {
        if (gen != m_scanGen)
            return;
        if (m_scanPorts.isEmpty() && m_pending == 0)
            return;
        emit logLine(QStringLiteral("扫描超过 40 秒，先收尾（有端口不回包，剩下的下一轮再说）"));
        m_scanPorts.clear();
        m_pending = 0;
        m_emitted = true;
        m_logScanEnd = false;
        emit listChanged();
    });

    pumpScan();
}

void CgaHub::refreshKnown()
{
    if (!m_scanPorts.isEmpty() || m_pending > 0)
        return;      // 正在扫，别叠加

    const QList<int> ports = m_inst.keys();
    if (ports.isEmpty())
        return;

    for (int i = 0; i < ports.size(); ++i)
    {
        if (ports.at(i) == m_skipPort)
            continue;
        m_scanPorts.enqueue(ports.at(i));
    }
    if (m_scanPorts.isEmpty())
        return;

    m_emitted = false;
    m_logScanEnd = false;   // 日常刷新：只更新界面，不写「扫描完成」
    ++m_scanGen;            // 让上一轮的全量扫描兜底定时器失效
    pumpScan();
}

void CgaHub::pumpScan()
{
    // 全量扫描时多开一路（64）以缩短最坏耗时；日常刷新用 32 更温和
    const int par = m_logScanEnd ? 64 : kParallel;
    while (!m_scanPorts.isEmpty() && m_pending < par)
    {
        const int port = m_scanPorts.dequeue();
        ++m_pending;
        m_emitted = false;
        // 全量扫描用 scan（2 秒超时），日常刷新用 status（5 秒）
        startGet(port, QStringLiteral("/cga/GetStatus"),
                 m_logScanEnd ? QStringLiteral("scan") : QStringLiteral("status"));
    }
}

void CgaHub::finishOne()
{
    if (m_pending > 0)
        --m_pending;

    if (m_pending == 0 && m_scanPorts.isEmpty())
    {
        m_emitted = true;
        emit listChanged();
        if (m_logScanEnd)
        {
            m_logScanEnd = false;
            emit logLine(QStringLiteral("扫描完成：%1 个实例").arg(m_inst.size()));
        }
        return;
    }

    // 边扫边刷新：扫到一半就能看到实例，不用等整轮扫完（每 120ms 最多刷一次）
    if (m_emitTimer.elapsed() > 120)
    {
        m_emitTimer.restart();
        emit listChanged();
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

    // 只有「本来认识的实例」突然读不到才值得记一笔；
    // 空端口不记日志、也不计数，否则一次全量扫描能刷上千行
    if (m_inst.contains(port))
    {
        const int n = m_failCount.value(port) + 1;
        if (n == 1 || n == 4 || n == 8)
            emit logLine(QStringLiteral("%1 读不到状态（第 %2 次）：%3")
                             .arg(port).arg(n).arg(reply->errorString()));
        noteFail(port);
    }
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

// 直接对指定端口读状态：不探端口，启动时先用上次记住的端口把界面填上
void CgaHub::refreshPorts(const QList<int> &ports)
{
    if (ports.isEmpty())
        return;
    if (!m_scanPorts.isEmpty() || m_pending > 0)
        return;

    m_emitted = false;
    ++m_scanGen;
    int n = 0;
    for (int i = 0; i < ports.size(); ++i)
    {
        if (ports.at(i) == m_skipPort)
            continue;
        ++m_pending;
        ++n;
        probe(ports.at(i), false);
    }
    if (n > 0)
        emit logLine(QStringLiteral("先读上次记住的 %1 个端口").arg(n));
}

// 自检一个端口：TCP 通不通、HTTP 回什么
// 只探一小段端口（拉起一个 CGA 之后用它找端口，不用扫 1000 个）
void CgaHub::scanRange(int from, int to)
{
    if (!m_scanPorts.isEmpty() || m_pending > 0)
    {
        emit logLine(QStringLiteral("正在刷新中，稍后再找端口"));
        return;
    }

    m_scanPorts.clear();
    for (int p = from; p <= to; ++p)
    {
        if (p >= kPortMin && p <= kPortMax && !m_inst.contains(p))
            m_scanPorts.enqueue(p);
    }

    if (m_scanPorts.isEmpty())
    {
        emit logLine(QStringLiteral("%1~%2 没有可探的端口（都已知）").arg(from).arg(to));
        return;
    }

    m_emitted = false;
    m_logScanEnd = true;
    ++m_scanGen;
    m_emitTimer.restart();
    emit logLine(QStringLiteral("在 %1~%2 里找新端口（%3 个）")
                     .arg(from).arg(to).arg(m_scanPorts.size()));
    pumpScan();
}

void CgaHub::diagnose(int port)
{
    emit logLine(QStringLiteral("=== 自检 %1 ===").arg(port));

    QTcpSocket *s = new QTcpSocket(this);
    connect(s, &QTcpSocket::connected, this, [this, port, s]() {
        emit logLine(QStringLiteral("自检 %1：TCP 连得上（服务在听）").arg(port));
        s->disconnectFromHost();
        s->deleteLater();
    });
    connect(s, &QTcpSocket::errorOccurred, this, [this, port, s](QAbstractSocket::SocketError) {
        emit logLine(QStringLiteral("自检 %1：TCP 连不上 —— %2").arg(port).arg(s->errorString()));
        s->deleteLater();
    });
    s->connectToHost(QStringLiteral("127.0.0.1"), static_cast<quint16>(port));

    QUrl url(QStringLiteral("http://127.0.0.1:%1/cga/GetStatus").arg(port));
    QNetworkRequest req(url);
    req.setRawHeader("Connection", "close");
    QNetworkReply *r = m_nam.get(req);
    QTimer *tm = new QTimer(r);
    tm->setSingleShot(true);
    connect(tm, &QTimer::timeout, r, &QNetworkReply::abort);
    tm->start(6000);
    connect(r, &QNetworkReply::finished, this, [this, port, r]() {
        const QByteArray b = r->readAll();
        const int code = r->attribute(QNetworkRequest::HttpStatusCodeAttribute).toInt();
        emit logLine(QStringLiteral("自检 %1：HTTP %2，%3 字节，错误：%4")
                         .arg(port).arg(code).arg(b.size())
                         .arg(r->error() == QNetworkReply::NoError
                                  ? QStringLiteral("无") : r->errorString()));
        emit logLine(QStringLiteral("自检 %1：返回内容 %2")
                         .arg(port).arg(QString::fromUtf8(b.left(200))));
        r->deleteLater();
    });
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

#include "cgahub.h"

#include <QNetworkReply>
#include <QNetworkRequest>
#include <QUrl>
#include <QJsonDocument>
#include <QJsonArray>
#include <QFileInfo>
#include <QVariant>

static const int kPortMin = 14396;
static const int kPortMax = 15395;
static const int kParallel = 48;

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
    tm->start(kind == QStringLiteral("proc") ? 2000 : 4000);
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
    if (!m_scanPorts.isEmpty() || m_pending > 0)
        return;

    m_scanPorts.clear();
    for (int p = kPortMin; p <= kPortMax; ++p)
        m_scanPorts.enqueue(p);

    m_emitted = false;
    emit logLine(QStringLiteral("开始全量扫描 %1 ~ %2").arg(kPortMin).arg(kPortMax));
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
        m_scanPorts.enqueue(ports.at(i));

    m_emitted = false;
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
            emit logLine(QStringLiteral("扫描完成：%1 个实例").arg(m_inst.size()));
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
            const int n = m_failCount.value(port) + 1;
            m_failCount.insert(port, n);
            if (n >= 3)
            {
                m_inst.remove(port);
                m_failCount.remove(port);
            }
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

    // 读不到状态，退回旧接口探测（这次不结束，等 fallback 回执）
    probe(port, true);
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

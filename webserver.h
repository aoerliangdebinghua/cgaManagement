#ifndef WEBSERVER_H
#define WEBSERVER_H

#include <QObject>
#include <QHash>
#include <QString>
#include <QByteArray>
#include <QList>

class QTcpServer;
class QTcpSocket;
class ManagerWindow;

// ------------------------------------------------------------------
// WebServer：管理器内置的极简 HTTP 服务，给手机/外网浏览器用
//   GET  /                手机页面（内嵌 HTML）
//   GET  /api/state       全部实例 + 队列 + 规则（要登录）
//   GET  /api/scripts     脚本列表（要登录）
//   POST /api/login       {pwd} → 种 cookie
//   POST /api/unlock      {pwd} → 允许写操作 10 分钟
//   POST /api/cmd         {action, ports, ...}
//   POST /api/queue       {op:add|remove, queue:lv|chore, names:[]}
//   POST /api/rules       {queue, rules:[{max,script}]}
//   POST /api/logout
// 没有 WebSocket，页面每秒拉一次 /api/state（手机够用，也不依赖额外 Qt 模块）
// ------------------------------------------------------------------
class WebServer : public QObject
{
    Q_OBJECT
public:
    explicit WebServer(ManagerWindow *win, QObject *parent = 0);
    ~WebServer();

    bool start(const QString &bindAddr, quint16 port, QString *err);
    void stop();
    bool isRunning() const;
    quint16 port() const { return m_port; }
    QString bindAddr() const { return m_bind; }

    // 口令：只存 salt + sha256(salt:pwd)
    void setPassword(const QString &pwd);          // 生成新 salt 并保存哈希
    void setPasswordHash(const QString &salt, const QString &hash);
    QString salt() const { return m_salt; }
    QString hash() const { return m_hash; }
    bool hasPassword() const { return !m_hash.isEmpty(); }
    QString newRandomPassword() const;             // 6 位数字

signals:
    void logLine(const QString &text);

private:
    struct Session
    {
        qint64 expire = 0;      // 登录有效期（毫秒时间戳）
        qint64 unlockUntil = 0; // 允许写操作到什么时候
        QString ip;
    };

    void onNewConnection();
    void onSocketRead(QTcpSocket *s);
    void handle(QTcpSocket *s, const QByteArray &method, const QString &path,
                const QHash<QByteArray, QByteArray> &headers, const QByteArray &body);

    void sendText(QTcpSocket *s, int code, const char *ctype, const QByteArray &body,
                  const QList<QByteArray> &extra = QList<QByteArray>());
    void sendJson(QTcpSocket *s, int code, const QByteArray &json,
                  const QList<QByteArray> &extra = QList<QByteArray>());
    void sendJson(QTcpSocket *s, int code, const class QJsonObject &obj,
                  const QList<QByteArray> &extra = QList<QByteArray>());

    QString cookieSid(const QHash<QByteArray, QByteArray> &headers) const;
    bool checkSession(const QHash<QByteArray, QByteArray> &headers, bool needUnlock,
                      QString *why, QString *sidOut) const;
    bool checkPwd(const QString &pwd) const;
    QString newSid() const;
    void audit(const QString &ip, const QString &what, const QString &detail, bool ok);

    QString clientIp(QTcpSocket *s) const;

    ManagerWindow *m_win = 0;
    QTcpServer *m_srv = 0;
    QString m_bind;
    quint16 m_port = 14900;

    QString m_salt;
    QString m_hash;

    QHash<QString, Session> m_sessions;
    QHash<QString, qint64> m_lockUntil;   // 暴力破解锁定
    QHash<QString, int> m_failCount;

    QString m_page;                       // 内嵌 HTML（懒加载）
};

#endif // WEBSERVER_H

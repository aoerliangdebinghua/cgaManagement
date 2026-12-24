#ifndef MANAGERWINDOW_H
#define MANAGERWINDOW_H

#include <QMainWindow>
#include <QMap>
#include <QStringList>
#include <QVector>
#include <QTimer>
#include <QList>
#include <QHash>

#include "cgadata.h"

class CgaHub;
class WebServer;
class CollapsibleSection;
class QTableWidget;
class QListWidget;
class QLabel;
class QComboBox;
class QSpinBox;
class QCheckBox;
class QPlainTextEdit;
class QPushButton;
class QVBoxLayout;

class ManagerWindow : public QMainWindow
{
    Q_OBJECT
public:
    explicit ManagerWindow(QWidget *parent = 0);
    ~ManagerWindow();

    // ---------------- 给网页控制入口用（webserver.cpp 调用）----------------
    QJsonObject webState();                       // 全部实例 + 队列 + 规则 + 参数
    QJsonObject webCommand(const QJsonObject &req);  // 单实例/批量动作
    QJsonObject webQueue(const QJsonObject &req);    // 队列增删
    QJsonObject webRules(const QJsonObject &req);    // 阶段规则改写
    QJsonObject webQueueOptions(const QJsonObject &req);  // 队列上三个勾选（自动重启/静止重启/秒数）
    QJsonObject webQueueRun(const QJsonObject &req);      // 队列批量执行（按 exe 上那套逻辑）
    QJsonArray  webScripts() const;                  // 可选脚本列表

private slots:
    void onListChanged();
    void onActionDone(int port, bool ok, const QString &msg);
    void onLogLine(const QString &text);
    void onAutoRefreshTick();
    void onSlowScan();

private:
    struct QueueView
    {
        QString id;
        CollapsibleSection *sec = 0;
        QListWidget *list = 0;
        QLabel *badge = 0;
        QCheckBox *autoChk = 0;
        QComboBox *actSel = 0;
        QComboBox *scriptSel = 0;
        QSpinBox *lineSpin = 0;
        QComboBox *delaySel = 0;
        QCheckBox *chkRestart = 0;   // 三态：空=关 / 方块=仅平时 / 对勾=含战斗
        QCheckBox *chkIdle = 0;      // 静止时自动重启
        QSpinBox *idleSpin = 0;      // 静止判定秒数
        QWidget *ruleBox = 0;
        QVBoxLayout *ruleLayout = 0;
        QLabel *preview = 0;
    };

    void buildUi();
    void buildTopBar(QVBoxLayout *root);
    void buildTableSection();
    void buildQueueSection(const QString &id, const QString &title,
                           bool withRules, bool withAuto);
    QueueView *qv(const QString &id) const;

    void refreshTable();
    void refreshQueues();
    void updateBadges();

    bool instanceByName(const QString &name, Instance *out) const;
    void addSelected(const QString &qid);
    void removeSelected(const QString &qid);
    void runOps(const QString &qid, bool all);
    void runAuto();
    void launchCga();               // 拉起一个 CGA，然后只在那一段端口里找它的端口
    void addPortManual();           // 手动指定一个端口加入
    void webSettings();             // 「网页控制…」设置对话框（开关/监听/端口/口令）
    void applyWebServer();          // 按当前设置启动或停止内置 HTTP 服务

    QStringList tableSelectedNames() const;
    QVector<int> tableSelectedPorts() const;

    // 行内操作（每行末尾的按钮）
    QWidget *makeRowActions(int port);
    void restartPort(int port);
    void stopPort(int port);
    void setLinePort(int port);
    void logoutPort(int port);
    void addPortToQueue(int port, const QString &qid);
    void removePortFromQueues(int port);
    void addNameToQueue(const QString &qid, const QString &name);
    void removeNameFromQueue(const QString &qid, const QString &name);

    // 静止判定 + 等待静止后再执行
    struct IdleRec
    {
        QString pos;
        qint64 since = 0;
    };
    struct PendingOp
    {
        int port = 0;
        QString name;
        QString act;
        QString path;
        int delay = 1500;
        bool restart = false;
        int idleSec = 5;
        bool waitNoBattle = false;   // 只在非战斗时执行（仅平时）
        qint64 queuedAt = 0;
    };
    void trackIdle();
    void processPending();
    void runScriptOps(const QVector<int> &ports, const QString &act,
                      const QString &path, int delay, bool alsoRestart);

    // 把队列里的「自动重启 / 静止重启 / 静止秒数」写回对应 CGA 的脚本页
    void scheduleOptionsPush();
    void pushQueueScriptOptions();

    int queueMinLevel(const QString &qid, bool *ok, QString *why) const;
    QString targetScript(const QString &qid, int minLevel) const;

    void rebuildRules(const QString &qid);
    void reloadScripts();
    void refreshScriptCombos();

    void saveState();
    void loadState();
    void logMsg(const QString &text);

    CgaHub *m_hub = 0;
    CollapsibleSection *m_tableSec = 0;
    QTableWidget *m_table = 0;
    QPlainTextEdit *m_log = 0;
    QLabel *m_status = 0;
    QCheckBox *m_autoRefresh = 0;
    QComboBox *m_intervalSel = 0;   // 自动刷新间隔（毫秒）
    QList<int> m_savedPorts;        // 上次见过的端口，启动时先读它们，不等扫描
    QString m_cgaExe;               // 上次选的 CGAssistant.exe 路径
    QTimer m_fastTimer;
    QTimer m_slowTimer;

    // 网页控制（内置 HTTP 服务，手机浏览器用）
    WebServer *m_web = 0;
    bool m_webEnabled = false;
    QString m_webBind;                  // 127.0.0.1 或 0.0.0.0
    quint16 m_webPort = 14900;
    QString m_webSalt;                  // 口令只存 salt + sha256
    QString m_webHash;

    QMap<QString, QueueView *> m_queues;
    QMap<QString, QStringList> m_qnames;
    QMap<QString, QVector<Rule> > m_rules;
    QMap<QString, bool> m_auto;
    QMap<QString, bool> m_collapsed;

    QHash<QString, QStringList> m_qtexts;   // 各队列上次渲染的文字，未变化就不重建行（避免按钮被刷新吃掉）
    QHash<int, IdleRec> m_idle;
    QList<PendingOp> m_pending;

    QList<int> m_rowPorts;   // 表格当前每行对应的 GUI 端口，用于判断是否需要重建行

    QString m_scriptRoot;
    QStringList m_scripts;

    // 自动换脚本的记忆/节流/熔断
    QMap<QString, QString> m_autoScript;
    QMap<QString, qint64> m_autoAt;
    QMap<QString, int> m_autoFail;

    QTimer *m_optTimer = 0;      // 选项写回的去抖定时器（改一下控件不用连发好几次）
    bool m_optMute = false;
    bool m_loadingState = false;   // 读盘过程中不要回写状态文件（否则会把没应用的默认值写回去）
    QString m_autoLastDiag;      // 上次打过的阶段规则诊断，内容没变就不重复打      // 读盘/初始化期间不写回，避免启动就把 CGA 的设置改掉

    bool m_inAuto = false;
    bool m_autoInFlight = false;
    int m_autoFailCount = 0;
};

#endif // MANAGERWINDOW_H

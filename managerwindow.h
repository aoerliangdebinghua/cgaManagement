#ifndef MANAGERWINDOW_H
#define MANAGERWINDOW_H

#include <QMainWindow>
#include <QMap>
#include <QStringList>
#include <QVector>
#include <QTimer>

#include "cgadata.h"

class CgaHub;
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

    QStringList tableSelectedNames() const;
    QVector<int> tableSelectedPorts() const;
    void tableOps(const QString &act);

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
    QTimer m_fastTimer;
    QTimer m_slowTimer;

    QMap<QString, QueueView *> m_queues;
    QMap<QString, QStringList> m_qnames;
    QMap<QString, QVector<Rule> > m_rules;
    QMap<QString, bool> m_auto;
    QMap<QString, bool> m_collapsed;

    QString m_scriptRoot;
    QStringList m_scripts;

    // 自动换脚本的记忆/节流/熔断
    QMap<QString, QString> m_autoScript;
    QMap<QString, qint64> m_autoAt;
    QMap<QString, int> m_autoFail;

    bool m_inAuto = false;
    bool m_autoInFlight = false;
    int m_autoFailCount = 0;
};

#endif // MANAGERWINDOW_H

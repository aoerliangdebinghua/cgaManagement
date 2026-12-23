#include "managerwindow.h"
#include "cgahub.h"
#include "widgets.h"

#include <QVBoxLayout>
#include <QHBoxLayout>
#include <QGridLayout>
#include <QLabel>
#include <QPushButton>
#include <QToolButton>
#include <QTableWidget>
#include <QHeaderView>
#include <QListWidget>
#include <QListWidgetItem>
#include <QComboBox>
#include <QSpinBox>
#include <QCheckBox>
#include <QPlainTextEdit>
#include <QMessageBox>
#include <QFileDialog>
#include <QInputDialog>
#include <QSplitter>
#include <QScrollArea>
#include <QFrame>
#include <QTableWidgetItem>
#include <QItemSelectionModel>
#include <QCoreApplication>
#include <QDateTime>
#include <QDir>
#include <QDirIterator>
#include <QFile>
#include <QFileInfo>
#include <QJsonDocument>
#include <QJsonObject>
#include <QJsonArray>
#include <QColor>
#include <QFont>
#include <algorithm>

static const int kColStatus = 0;
static const int kColPort = 1;
static const int kColAcc = 2;
static const int kColLine = 3;
static const int kColName = 4;
static const int kColLv = 5;
static const int kColPet = 6;
static const int kColPetLv = 7;
static const int kColTeam = 8;
static const int kColMap = 9;
static const int kColScript = 10;
static const int kColCount = 11;

static QString statePath()
{
    return QCoreApplication::applicationDirPath() + QStringLiteral("/manager-state.json");
}

static QTableWidgetItem *mkItem(const QString &text)
{
    QTableWidgetItem *it = new QTableWidgetItem(text);
    it->setFlags(Qt::ItemIsSelectable | Qt::ItemIsEnabled);
    return it;
}

// ==================================================================
ManagerWindow::ManagerWindow(QWidget *parent)
    : QMainWindow(parent)
{
    setWindowTitle(QStringLiteral("CGA 多开管理器 v1.0"));
    resize(1400, 940);
    setMinimumSize(1080, 680);

    m_hub = new CgaHub(this);
    connect(m_hub, &CgaHub::listChanged, this, &ManagerWindow::onListChanged);
    connect(m_hub, &CgaHub::actionDone, this, &ManagerWindow::onActionDone);
    connect(m_hub, &CgaHub::logLine, this, &ManagerWindow::onLogLine);

    buildUi();
    loadState();
    reloadScripts();
    refreshScriptCombos();
    rebuildRules(QStringLiteral("pet"));
    rebuildRules(QStringLiteral("lv"));

    refreshTable();
    refreshQueues();
    updateBadges();

    m_fastTimer.setInterval(3000);
    connect(&m_fastTimer, &QTimer::timeout, this, &ManagerWindow::onAutoRefreshTick);
    m_fastTimer.start();

    m_slowTimer.setInterval(60000);
    connect(&m_slowTimer, &QTimer::timeout, this, &ManagerWindow::onSlowScan);
    m_slowTimer.start();

    QTimer::singleShot(400, this, [this]() { m_hub->fullScan(); });

    logMsg(QStringLiteral("管理器已启动。若列表空白，点「全量扫描」，并确认各 CGA 已运行。"));
}

ManagerWindow::~ManagerWindow()
{
}

// ==================================================================
// 界面
// ==================================================================
void ManagerWindow::buildUi()
{
    QWidget *central = new QWidget(this);
    QVBoxLayout *root = new QVBoxLayout(central);
    root->setContentsMargins(8, 6, 8, 6);
    root->setSpacing(6);

    buildTopBar(root);
    buildTableSection();

    buildQueueSection(QStringLiteral("pet"),
                      QStringLiteral("练宠队列（按出战宠物最低等级）"), true, true);
    buildQueueSection(QStringLiteral("lv"),
                      QStringLiteral("练级队列（按角色与出战宠物最低等级）"), true, true);
    buildQueueSection(QStringLiteral("chore"),
                      QStringLiteral("杂务队列（只做批量操作）"), false, false);

    QSplitter *sp = new QSplitter(Qt::Vertical, central);
    sp->setChildrenCollapsible(false);
    if (m_tableSec)
        sp->addWidget(m_tableSec);

    QScrollArea *sa = new QScrollArea(sp);
    sa->setWidgetResizable(true);
    sa->setFrameShape(QFrame::NoFrame);

    QWidget *qholder = new QWidget(sa);
    QVBoxLayout *ql = new QVBoxLayout(qholder);
    ql->setContentsMargins(0, 0, 0, 0);
    ql->setSpacing(6);

    const QStringList ids = QStringList() << QStringLiteral("pet")
                                          << QStringLiteral("lv")
                                          << QStringLiteral("chore");
    for (int i = 0; i < ids.size(); ++i)
    {
        QueueView *v = m_queues.value(ids.at(i));
        if (v && v->sec)
            ql->addWidget(v->sec);
    }
    ql->addStretch(1);
    sa->setWidget(qholder);
    sp->addWidget(sa);
    sp->setStretchFactor(0, 3);
    sp->setStretchFactor(1, 4);
    sp->setSizes(QList<int>() << 320 << 640);

    root->addWidget(sp, 1);

    CollapsibleSection *logSec = new CollapsibleSection(QStringLiteral("日志"), central);
    QVBoxLayout *logLay = new QVBoxLayout(logSec->content());
    logLay->setContentsMargins(2, 2, 2, 2);
    m_log = new QPlainTextEdit(logSec->content());
    m_log->setReadOnly(true);
    m_log->setMaximumBlockCount(800);
    m_log->setFixedHeight(120);
    QFont lf = m_log->font();
    lf.setPointSize(9);
    m_log->setFont(lf);
    logLay->addWidget(m_log);
    root->addWidget(logSec, 0);

    connect(logSec, &CollapsibleSection::collapsedChanged, this, [this](bool c) {
        m_collapsed.insert(QStringLiteral("log"), c);
        saveState();
    });

    setCentralWidget(central);
}

void ManagerWindow::buildTopBar(QVBoxLayout *root)
{
    QWidget *bar = new QWidget(this);
    QHBoxLayout *h = new QHBoxLayout(bar);
    h->setContentsMargins(0, 0, 0, 0);
    h->setSpacing(6);

    QPushButton *scanBtn = new QPushButton(QStringLiteral("全量扫描"), bar);
    QPushButton *reloadBtn = new QPushButton(QStringLiteral("立即刷新"), bar);
    m_autoRefresh = new QCheckBox(QStringLiteral("自动刷新（3 秒）"), bar);
    m_autoRefresh->setChecked(true);

    QPushButton *dirBtn = new QPushButton(QStringLiteral("脚本目录…"), bar);

    m_status = new QLabel(QStringLiteral("就绪"), bar);
    m_status->setStyleSheet(QStringLiteral("color:#555;"));

    h->addWidget(scanBtn);
    h->addWidget(reloadBtn);
    h->addWidget(m_autoRefresh);
    h->addWidget(dirBtn);
    h->addStretch(1);
    h->addWidget(m_status);

    root->addWidget(bar, 0);

    connect(scanBtn, &QPushButton::clicked, this, &ManagerWindow::onSlowScan);
    connect(reloadBtn, &QPushButton::clicked, this, [this]() {
        m_hub->refreshKnown();
        if (m_hub->instances().isEmpty())
            m_hub->fullScan();
    });
    connect(m_autoRefresh, &QCheckBox::toggled, this, [this](bool on) {
        if (on)
            m_fastTimer.start();
        else
            m_fastTimer.stop();
    });
    connect(dirBtn, &QPushButton::clicked, this, [this]() {
        const QString d = QFileDialog::getExistingDirectory(
            this, QStringLiteral("选择 CGAssistantJS 的脚本根目录（例如 ...\\CGAssistantJS-master\\leo）"),
            m_scriptRoot);
        if (d.isEmpty())
            return;
        m_scriptRoot = d;
        reloadScripts();
        refreshScriptCombos();
        rebuildRules(QStringLiteral("pet"));
        rebuildRules(QStringLiteral("lv"));
        saveState();
    });
}

void ManagerWindow::buildTableSection()
{
    CollapsibleSection *sec = new CollapsibleSection(QStringLiteral("总列表（所有运行中的 CGA）"), this);
    m_tableSec = sec;
    QWidget *c = sec->content();
    QVBoxLayout *cl = new QVBoxLayout(c);
    cl->setContentsMargins(2, 2, 2, 2);
    cl->setSpacing(4);

    m_table = new QTableWidget(c);
    m_table->setColumnCount(kColCount);
    QStringList heads;
    heads << QStringLiteral("状态") << QStringLiteral("端口") << QStringLiteral("帐号")
          << QStringLiteral("线路") << QStringLiteral("角色") << QStringLiteral("等级")
          << QStringLiteral("出战宠物") << QStringLiteral("宠等") << QStringLiteral("队伍")
          << QStringLiteral("地图") << QStringLiteral("脚本");
    m_table->setHorizontalHeaderLabels(heads);
    m_table->verticalHeader()->setVisible(false);
    m_table->setSelectionBehavior(QAbstractItemView::SelectRows);
    m_table->setSelectionMode(QAbstractItemView::ExtendedSelection);
    m_table->setEditTriggers(QAbstractItemView::NoEditTriggers);
    m_table->setAlternatingRowColors(true);
    m_table->horizontalHeader()->setStretchLastSection(true);
    for (int c = 0; c < kColCount; ++c)
    {
        if (c == kColName || c == kColPet || c == kColMap || c == kColScript)
            m_table->horizontalHeader()->setSectionResizeMode(c, QHeaderView::Interactive);
        else
            m_table->horizontalHeader()->setSectionResizeMode(c, QHeaderView::ResizeToContents);
    }
    m_table->setColumnWidth(kColName, 110);
    m_table->setColumnWidth(kColPet, 120);
    m_table->setColumnWidth(kColMap, 170);
    m_table->setColumnWidth(kColScript, 200);
    m_table->setMinimumHeight(230);
    cl->addWidget(m_table, 1);

    QWidget *btns = new QWidget(c);
    QHBoxLayout *bh = new QHBoxLayout(btns);
    bh->setContentsMargins(0, 0, 0, 0);
    bh->setSpacing(6);

    QPushButton *toPet = new QPushButton(QStringLiteral("加入 练宠队列"), btns);
    QPushButton *toLv = new QPushButton(QStringLiteral("加入 练级队列"), btns);
    QPushButton *toChore = new QPushButton(QStringLiteral("加入 杂务队列"), btns);
    QPushButton *restart = new QPushButton(QStringLiteral("重启脚本"), btns);
    QPushButton *stop = new QPushButton(QStringLiteral("停止脚本"), btns);
    QPushButton *line = new QPushButton(QStringLiteral("改线路"), btns);
    QPushButton *logout = new QPushButton(QStringLiteral("登出"), btns);

    bh->addWidget(toPet);
    bh->addWidget(toLv);
    bh->addWidget(toChore);
    bh->addSpacing(12);
    bh->addWidget(restart);
    bh->addWidget(stop);
    bh->addWidget(line);
    bh->addWidget(logout);
    bh->addStretch(1);
    cl->addWidget(btns, 0);

    connect(toPet, &QPushButton::clicked, this, [this]() { addSelected(QStringLiteral("pet")); });
    connect(toLv, &QPushButton::clicked, this, [this]() { addSelected(QStringLiteral("lv")); });
    connect(toChore, &QPushButton::clicked, this, [this]() { addSelected(QStringLiteral("chore")); });
    connect(restart, &QPushButton::clicked, this, [this]() { tableOps(QStringLiteral("restart")); });
    connect(stop, &QPushButton::clicked, this, [this]() { tableOps(QStringLiteral("stop")); });
    connect(line, &QPushButton::clicked, this, [this]() { tableOps(QStringLiteral("line")); });
    connect(logout, &QPushButton::clicked, this, [this]() { tableOps(QStringLiteral("logout")); });
}

void ManagerWindow::buildQueueSection(const QString &id,
                                      const QString &title, bool withRules, bool withAuto)
{
    CollapsibleSection *sec = new CollapsibleSection(title, this);
    QueueView *v = new QueueView;
    v->id = id;
    v->sec = sec;

    v->badge = new QLabel(QStringLiteral("—"), sec);
    v->badge->setStyleSheet(QStringLiteral("color:#1f6feb;"));
    sec->headerLayout()->addWidget(v->badge);

    if (withAuto)
    {
        v->autoChk = new QCheckBox(QStringLiteral("自动换脚本"), sec);
        v->autoChk->setChecked(true);
        sec->headerLayout()->addWidget(v->autoChk);
        connect(v->autoChk, &QCheckBox::toggled, this, [this, id](bool on) {
            m_auto.insert(id, on);
            saveState();
            runAuto();
        });
    }

    QWidget *c = sec->content();
    QVBoxLayout *cl = new QVBoxLayout(c);
    cl->setContentsMargins(4, 4, 4, 4);
    cl->setSpacing(4);

    // ---- 批量操作条 ----
    QWidget *ops = new QWidget(c);
    QHBoxLayout *oh = new QHBoxLayout(ops);
    oh->setContentsMargins(0, 0, 0, 0);
    oh->setSpacing(6);

    v->actSel = new QComboBox(ops);
    v->actSel->addItem(QStringLiteral("换脚本"), QStringLiteral("load"));
    v->actSel->addItem(QStringLiteral("重新载入并重启"), QStringLiteral("restart"));
    v->actSel->addItem(QStringLiteral("启动脚本"), QStringLiteral("start"));
    v->actSel->addItem(QStringLiteral("停止脚本"), QStringLiteral("stop"));
    v->actSel->addItem(QStringLiteral("换线路"), QStringLiteral("line"));
    v->actSel->addItem(QStringLiteral("登出"), QStringLiteral("logout"));
    v->actSel->addItem(QStringLiteral("移出队列"), QStringLiteral("remove"));

    v->scriptSel = new QComboBox(ops);
    v->scriptSel->setMinimumWidth(220);

    v->lineSpin = new QSpinBox(ops);
    v->lineSpin->setRange(1, 30);
    v->lineSpin->setValue(1);

    v->delaySel = new QComboBox(ops);
    v->delaySel->addItem(QStringLiteral("延迟 0"), 0);
    v->delaySel->addItem(QStringLiteral("延迟 0.5 秒"), 500);
    v->delaySel->addItem(QStringLiteral("延迟 1.5 秒"), 1500);
    v->delaySel->addItem(QStringLiteral("延迟 3 秒"), 3000);
    v->delaySel->setCurrentIndex(2);

    QPushButton *doSel = new QPushButton(QStringLiteral("对选中执行"), ops);
    QPushButton *doAll = new QPushButton(QStringLiteral("对全队列执行"), ops);

    oh->addWidget(v->actSel);
    oh->addWidget(v->scriptSel, 1);
    oh->addWidget(new QLabel(QStringLiteral("线"), ops));
    oh->addWidget(v->lineSpin);
    oh->addWidget(v->delaySel);
    oh->addWidget(doSel);
    oh->addWidget(doAll);
    cl->addWidget(ops);

    // ---- 列表 ----
    v->list = new QListWidget(c);
    v->list->setSelectionMode(QAbstractItemView::ExtendedSelection);
    v->list->setFixedHeight(124);
    cl->addWidget(v->list, 1);

    // ---- 阶段规则 ----
    if (withRules)
    {
        v->ruleBox = new QWidget(c);
        QVBoxLayout *rl = new QVBoxLayout(v->ruleBox);
        rl->setContentsMargins(0, 0, 0, 0);
        rl->setSpacing(2);

        QWidget *head = new QWidget(v->ruleBox);
        QHBoxLayout *hh = new QHBoxLayout(head);
        hh->setContentsMargins(0, 0, 0, 0);
        hh->addWidget(new QLabel(QStringLiteral("阶段规则（取队列内最低等级，命中最近的一档）"), head));
        QPushButton *addRule = new QPushButton(QStringLiteral("添加一档"), head);
        hh->addWidget(addRule);
        hh->addStretch(1);
        rl->addWidget(head);

        QWidget *rows = new QWidget(v->ruleBox);
        v->ruleLayout = new QVBoxLayout(rows);
        v->ruleLayout->setContentsMargins(0, 0, 0, 0);
        v->ruleLayout->setSpacing(2);
        rl->addWidget(rows);

        v->preview = new QLabel(QStringLiteral("当前：—"), v->ruleBox);
        v->preview->setStyleSheet(QStringLiteral("color:#555;"));
        rl->addWidget(v->preview);

        cl->addWidget(v->ruleBox);

        connect(addRule, &QPushButton::clicked, this, [this, id]() {
            Rule r;
            r.maxLevel = 200;
            r.script = QString();
            m_rules[id].append(r);
            rebuildRules(id);
            saveState();
        });
    }

    cl->addStretch(0);

    // 动作切换时启停相关控件
    connect(v->actSel, static_cast<void (QComboBox::*)(int)>(&QComboBox::currentIndexChanged),
            this, [v](int) {
        const QString a = v->actSel->currentData().toString();
        v->scriptSel->setEnabled(a == QStringLiteral("load") || a == QStringLiteral("restart")
                                 || a == QStringLiteral("start"));
        v->lineSpin->setEnabled(a == QStringLiteral("line"));
    });
    connect(doSel, &QPushButton::clicked, this, [this, id]() { runOps(id, false); });
    connect(doAll, &QPushButton::clicked, this, [this, id]() { runOps(id, true); });
    connect(v->list, &QListWidget::itemDoubleClicked, this, [this, id](QListWidgetItem *) {
        removeSelected(id);
    });

    connect(sec, &CollapsibleSection::collapsedChanged, this, [this, id](bool col) {
        m_collapsed.insert(id, col);
        saveState();
    });

    m_queues.insert(id, v);
}

ManagerWindow::QueueView *ManagerWindow::qv(const QString &id) const
{
    return m_queues.value(id);
}

// ==================================================================
// 刷新
// ==================================================================
void ManagerWindow::refreshTable()
{
    if (!m_table)
        return;

    const QHash<int, Instance> &all = m_hub->instances();

    QStringList keep;
    {
        const QList<QTableWidgetItem *> sel = m_table->selectedItems();
        for (int i = 0; i < sel.size(); ++i)
        {
            if (sel.at(i)->column() == kColName)
                keep.append(sel.at(i)->text());
        }
    }

    QList<int> ports = all.keys();
    std::sort(ports.begin(), ports.end());

    m_table->setUpdatesEnabled(false);
    m_table->setRowCount(ports.size());

    for (int r = 0; r < ports.size(); ++r)
    {
        const Instance in = all.value(ports.at(r));

        QString st = in.phase;
        QColor stColor(0x55, 0x55, 0x55);
        if (in.legacy)
        {
            st = QStringLiteral("旧版");
            stColor = QColor(0x88, 0x88, 0x88);
        }
        else if (in.inbattle)
        {
            stColor = QColor(0xb3, 0x5c, 0x00);
        }
        else if (in.phase == QStringLiteral("正常"))
        {
            stColor = QColor(0x1a, 0x7f, 0x37);
        }
        else if (in.phase == QStringLiteral("切图/登录中"))
        {
            stColor = QColor(0x9a, 0x7b, 0x00);
        }

        QTableWidgetItem *itSt = mkItem(st);
        itSt->setForeground(stColor);
        m_table->setItem(r, kColStatus, itSt);

        m_table->setItem(r, kColPort, mkItem(QString::number(in.guiport)));
        m_table->setItem(r, kColAcc, mkItem(in.account.user.isEmpty()
                                                ? QStringLiteral("—")
                                                : in.account.user));
        m_table->setItem(r, kColLine, mkItem(in.player.line > 0
                                                 ? QString::number(in.player.line)
                                                 : QStringLiteral("—")));

        QTableWidgetItem *itName = mkItem(in.player.name.isEmpty()
                                              ? QStringLiteral("—")
                                              : in.player.name);
        if (in.player.name.isEmpty())
            itName->setForeground(QColor(0x99, 0x99, 0x99));
        QFont bf = itName->font();
        bf.setBold(true);
        itName->setFont(bf);
        m_table->setItem(r, kColName, itName);

        m_table->setItem(r, kColLv, mkItem(in.player.level > 0
                                               ? QString::number(in.player.level)
                                               : QStringLiteral("—")));
        m_table->setItem(r, kColPet, mkItem(in.pet.name.isEmpty()
                                                ? QStringLiteral("—")
                                                : in.pet.name));
        m_table->setItem(r, kColPetLv, mkItem(in.pet.level > 0
                                                  ? QString::number(in.pet.level)
                                                  : QStringLiteral("—")));

        QString team;
        if (in.teamCount > 1)
            team = (in.isLeader ? QStringLiteral("队长 %1人") : QStringLiteral("队员 %1人"))
                       .arg(in.teamCount);
        else if (in.teamCount == 1)
            team = QStringLiteral("单人");
        else
            team = QStringLiteral("—");
        m_table->setItem(r, kColTeam, mkItem(team));

        QString map = in.mapname;
        if (!map.isEmpty() && (in.mapx != 0 || in.mapy != 0))
            map += QStringLiteral(" (%1,%2)").arg(in.mapx).arg(in.mapy);
        if (map.isEmpty())
            map = QStringLiteral("—");
        m_table->setItem(r, kColMap, mkItem(map));

        QString sc = in.script.name.isEmpty() ? QStringLiteral("—") : in.script.name;
        if (!in.script.name.isEmpty())
            sc += in.script.running ? QStringLiteral(" ●") : QStringLiteral(" ○");
        QTableWidgetItem *itSc = mkItem(sc);
        if (!in.script.running)
            itSc->setForeground(QColor(0x88, 0x88, 0x88));
        m_table->setItem(r, kColScript, itSc);
    }

    m_table->setUpdatesEnabled(true);

    if (!keep.isEmpty())
    {
        for (int r = 0; r < m_table->rowCount(); ++r)
        {
            QTableWidgetItem *nm = m_table->item(r, kColName);
            if (nm && keep.contains(nm->text()))
            {
                m_table->selectionModel()->select(
                    m_table->model()->index(r, 0),
                    QItemSelectionModel::Select | QItemSelectionModel::Rows);
            }
        }
    }

    m_status->setText(QStringLiteral("实例 %1 个").arg(ports.size()));
}

void ManagerWindow::refreshQueues()
{
    const QStringList ids = m_queues.keys();
    for (int qi = 0; qi < ids.size(); ++qi)
    {
        QueueView *v = m_queues.value(ids.at(qi));
        if (!v || !v->list)
            continue;

        QStringList keep;
        const QList<QListWidgetItem *> sel = v->list->selectedItems();
        for (int i = 0; i < sel.size(); ++i)
            keep.append(sel.at(i)->data(Qt::UserRole).toString());

        v->list->clear();

        const QStringList names = m_qnames.value(ids.at(qi));
        for (int i = 0; i < names.size(); ++i)
        {
            const QString name = names.at(i);
            Instance in;
            QString text;
            if (instanceByName(name, &in))
            {
                text = name;
                if (in.player.level > 0)
                    text += QStringLiteral("  Lv%1").arg(in.player.level);
                if (!in.pet.name.isEmpty())
                    text += QStringLiteral("  ·  %1 Lv%2").arg(in.pet.name).arg(in.pet.level);
                if (in.player.line > 0)
                    text += QStringLiteral("  ·  线%1").arg(in.player.line);
                if (!in.script.name.isEmpty())
                    text += QStringLiteral("  ·  %1%2").arg(in.script.name,
                        in.script.running ? QStringLiteral(" ●") : QStringLiteral(" ○"));
                if (in.inbattle)
                    text += QStringLiteral("  [战斗中]");
            }
            else
            {
                text = name + QStringLiteral("  （未找到实例）");
            }

            QListWidgetItem *it = new QListWidgetItem(text, v->list);
            it->setData(Qt::UserRole, name);
            if (!instanceByName(name, &in))
                it->setForeground(QColor(0x99, 0x99, 0x99));
            if (keep.contains(name))
                it->setSelected(true);
        }
    }
}

void ManagerWindow::updateBadges()
{
    const QStringList ids = QStringList() << QStringLiteral("pet") << QStringLiteral("lv");
    for (int i = 0; i < ids.size(); ++i)
    {
        QueueView *v = m_queues.value(ids.at(i));
        if (!v)
            continue;

        bool ok = false;
        QString why;
        const int lv = queueMinLevel(ids.at(i), &ok, &why);
        if (!ok)
        {
            v->badge->setText(QStringLiteral("—"));
            if (v->preview)
                v->preview->setText(QStringLiteral("当前：%1").arg(why));
            continue;
        }

        const QString tgt = targetScript(ids.at(i), lv);
        const QString tn = tgt.isEmpty() ? QStringLiteral("无匹配档位")
                                         : QFileInfo(tgt).fileName();

        v->badge->setText(QStringLiteral("最低 Lv%1 → %2").arg(lv).arg(tn));
        if (v->preview)
            v->preview->setText(QStringLiteral("当前：队列最低 Lv%1，应换 %2%3")
                                    .arg(lv)
                                    .arg(tn)
                                    .arg(m_auto.value(ids.at(i), false)
                                             ? QStringLiteral("（自动换已开）")
                                             : QStringLiteral("（自动换已关）")));
    }
}

// ==================================================================
// 查找 / 加队列
// ==================================================================
bool ManagerWindow::instanceByName(const QString &name, Instance *out) const
{
    const QHash<int, Instance> &all = m_hub->instances();
    QHash<int, Instance>::const_iterator it = all.constBegin();
    for (; it != all.constEnd(); ++it)
    {
        if (it.value().player.name == name)
        {
            if (out)
                *out = it.value();
            return true;
        }
    }
    return false;
}

QStringList ManagerWindow::tableSelectedNames() const
{
    QStringList names;
    if (!m_table)
        return names;

    QList<int> rows;
    const QList<QTableWidgetItem *> sel = m_table->selectedItems();
    for (int i = 0; i < sel.size(); ++i)
    {
        const int r = sel.at(i)->row();
        if (!rows.contains(r))
            rows.append(r);
    }
    std::sort(rows.begin(), rows.end());

    for (int i = 0; i < rows.size(); ++i)
    {
        QTableWidgetItem *nm = m_table->item(rows.at(i), kColName);
        if (nm && nm->text() != QStringLiteral("—"))
            names.append(nm->text());
    }
    return names;
}

QVector<int> ManagerWindow::tableSelectedPorts() const
{
    QVector<int> ports;
    const QStringList names = tableSelectedNames();
    for (int i = 0; i < names.size(); ++i)
    {
        Instance in;
        if (instanceByName(names.at(i), &in) && !in.legacy)
            ports.append(in.guiport);
    }
    return ports;
}

void ManagerWindow::addSelected(const QString &qid)
{
    const QStringList names = tableSelectedNames();
    if (names.isEmpty())
    {
        logMsg(QStringLiteral("先在总列表里选中角色"));
        return;
    }

    QStringList &mine = m_qnames[qid];
    QStringList others;
    others << QStringLiteral("pet") << QStringLiteral("lv") << QStringLiteral("chore");
    others.removeAll(qid);

    int added = 0;
    for (int i = 0; i < names.size(); ++i)
    {
        const QString n = names.at(i);
        // 一个角色只允许在一个队列里
        for (int k = 0; k < others.size(); ++k)
        {
            QStringList &ol = m_qnames[others.at(k)];
            ol.removeAll(n);
        }
        if (!mine.contains(n))
        {
            mine.append(n);
            ++added;
        }
    }

    refreshQueues();
    updateBadges();
    saveState();
    logMsg(QStringLiteral("加入 %1 队列：%2 个角色").arg(qid).arg(added));
}

void ManagerWindow::removeSelected(const QString &qid)
{
    QueueView *v = m_queues.value(qid);
    if (!v || !v->list)
        return;

    QStringList kill;
    const QList<QListWidgetItem *> sel = v->list->selectedItems();
    for (int i = 0; i < sel.size(); ++i)
        kill.append(sel.at(i)->data(Qt::UserRole).toString());

    if (kill.isEmpty())
        return;

    QStringList &mine = m_qnames[qid];
    for (int i = 0; i < kill.size(); ++i)
        mine.removeAll(kill.at(i));

    refreshQueues();
    updateBadges();
    saveState();
}

// ==================================================================
// 批量操作
// ==================================================================
void ManagerWindow::runOps(const QString &qid, bool all)
{
    QueueView *v = m_queues.value(qid);
    if (!v)
        return;

    QStringList names;
    if (all)
    {
        names = m_qnames.value(qid);
    }
    else
    {
        const QList<QListWidgetItem *> sel = v->list->selectedItems();
        for (int i = 0; i < sel.size(); ++i)
            names.append(sel.at(i)->data(Qt::UserRole).toString());
    }

    if (names.isEmpty())
    {
        logMsg(QStringLiteral("队列里没有可操作的角色"));
        return;
    }

    const QString act = v->actSel->currentData().toString();

    if (act == QStringLiteral("remove"))
    {
        QStringList &mine = m_qnames[qid];
        for (int i = 0; i < names.size(); ++i)
            mine.removeAll(names.at(i));
        refreshQueues();
        updateBadges();
        saveState();
        return;
    }

    if (act == QStringLiteral("line"))
    {
        const int line = v->lineSpin->value();
        QVector<int> ports;
        for (int i = 0; i < names.size(); ++i)
        {
            Instance in;
            if (!instanceByName(names.at(i), &in))
                continue;
            if (in.legacy)
                continue;
            if (in.inbattle)
            {
                logMsg(QStringLiteral("%1 正在战斗，跳过换线").arg(names.at(i)));
                continue;
            }
            ports.append(in.guiport);
        }
        if (ports.isEmpty())
            return;

        QJsonObject p;
        p.insert(QStringLiteral("line"), line);
        p.insert(QStringLiteral("logout"), true);
        m_hub->enqueueSetAccount(ports, p);
        logMsg(QStringLiteral("换线路 → 线%1，%2 个实例").arg(line).arg(ports.size()));
        return;
    }

    if (act == QStringLiteral("logout"))
    {
        QVector<int> ports;
        for (int i = 0; i < names.size(); ++i)
        {
            Instance in;
            if (!instanceByName(names.at(i), &in) || in.legacy)
                continue;
            if (in.inbattle)
            {
                logMsg(QStringLiteral("%1 正在战斗，跳过登出").arg(names.at(i)));
                continue;
            }
            ports.append(in.guiport);
        }
        if (ports.isEmpty())
            return;

        QJsonObject p;
        p.insert(QStringLiteral("logout"), true);
        m_hub->enqueueSetAccount(ports, p);
        logMsg(QStringLiteral("登出 %1 个实例").arg(ports.size()));
        return;
    }

    // 脚本类
    QVector<int> ports;
    for (int i = 0; i < names.size(); ++i)
    {
        Instance in;
        if (!instanceByName(names.at(i), &in) || in.legacy)
            continue;
        ports.append(in.guiport);
    }
    if (ports.isEmpty())
    {
        logMsg(QStringLiteral("没有可下发的实例"));
        return;
    }

    QJsonObject p;
    const QString scriptPath = v->scriptSel->currentData().toString();
    if (act == QStringLiteral("load") || act == QStringLiteral("restart")
        || act == QStringLiteral("start"))
    {
        if (scriptPath.isEmpty())
        {
            logMsg(QStringLiteral("先在上面选一个脚本（脚本列表来自「脚本目录」）"));
            return;
        }
        p.insert(QStringLiteral("path"), scriptPath);
    }
    p.insert(QStringLiteral("delay"), v->delaySel->currentData().toInt());

    m_hub->enqueueActions(ports, act, p);
}

void ManagerWindow::tableOps(const QString &act)
{
    const QVector<int> ports = tableSelectedPorts();
    if (ports.isEmpty())
    {
        logMsg(QStringLiteral("先在总列表里选中角色"));
        return;
    }

    if (act == QStringLiteral("line"))
    {
        bool ok = false;
        const int line = QInputDialog::getInt(this, QStringLiteral("改线路"),
                                              QStringLiteral("目标线路（改完自动重新登录）"),
                                              1, 1, 30, 1, &ok);
        if (!ok)
            return;
        QJsonObject p;
        p.insert(QStringLiteral("line"), line);
        p.insert(QStringLiteral("logout"), true);
        m_hub->enqueueSetAccount(ports, p);
        return;
    }

    if (act == QStringLiteral("logout"))
    {
        QJsonObject p;
        p.insert(QStringLiteral("logout"), true);
        m_hub->enqueueSetAccount(ports, p);
        return;
    }

    QJsonObject p;
    p.insert(QStringLiteral("delay"), 1500);
    m_hub->enqueueActions(ports, act, p);
}

// ==================================================================
// 自动换脚本
// ==================================================================
int ManagerWindow::queueMinLevel(const QString &qid, bool *ok, QString *why) const
{
    if (ok)
        *ok = false;

    const QStringList names = m_qnames.value(qid);
    if (names.isEmpty())
    {
        if (why)
            *why = QStringLiteral("队列为空");
        return 0;
    }

    bool got = false;
    int best = 0;
    int skipped = 0;

    for (int i = 0; i < names.size(); ++i)
    {
        Instance in;
        if (!instanceByName(names.at(i), &in))
        {
            ++skipped;
            continue;
        }
        if (in.legacy || !in.ingame)
        {
            ++skipped;
            continue;
        }

        int lv = 0;
        if (qid == QStringLiteral("pet"))
        {
            if (in.pet.name.isEmpty() || in.pet.level <= 0)
            {
                ++skipped;
                continue;
            }
            lv = in.pet.level;
        }
        else
        {
            if (in.player.level <= 0)
            {
                ++skipped;
                continue;
            }
            lv = in.player.level;
            if (!in.pet.name.isEmpty() && in.pet.level > 0 && in.pet.level < lv)
                lv = in.pet.level;   // 高级人物带低级宠，按宠算
        }

        if (!got || lv < best)
        {
            best = lv;
            got = true;
        }
    }

    if (!got)
    {
        if (why)
            *why = QStringLiteral("队列里没有读到有效等级（%1 个跳过）").arg(skipped);
        return 0;
    }

    if (ok)
        *ok = true;
    if (why)
        *why = QStringLiteral("最低 Lv%1").arg(best);
    return best;
}

QString ManagerWindow::targetScript(const QString &qid, int minLevel) const
{
    const QVector<Rule> rules = m_rules.value(qid);
    QString best;
    int bestMax = 0;

    for (int i = 0; i < rules.size(); ++i)
    {
        if (rules.at(i).script.isEmpty())
            continue;
        if (rules.at(i).maxLevel < minLevel)
            continue;
        if (best.isEmpty() || rules.at(i).maxLevel < bestMax)
        {
            bestMax = rules.at(i).maxLevel;
            best = rules.at(i).script;
        }
    }
    return best;
}

void ManagerWindow::runAuto()
{
    if (m_inAuto)
        return;
    m_inAuto = true;

    const QStringList ids = QStringList() << QStringLiteral("pet") << QStringLiteral("lv");
    for (int qi = 0; qi < ids.size(); ++qi)
    {
        const QString qid = ids.at(qi);
        if (!m_auto.value(qid, false))
            continue;
        if (m_rules.value(qid).isEmpty())
            continue;

        bool ok = false;
        QString why;
        const int lv = queueMinLevel(qid, &ok, &why);
        if (!ok)
            continue;

        const QString tgt = targetScript(qid, lv);
        if (tgt.isEmpty())
            continue;

        const QString tgtName = QFileInfo(tgt).fileName();
        const qint64 now = QDateTime::currentMSecsSinceEpoch();
        if (m_autoScript.value(qid) == tgtName && now - m_autoAt.value(qid) < 60000)
            continue;

        QVector<int> ports;
        bool busy = false;
        const QStringList names = m_qnames.value(qid);
        for (int i = 0; i < names.size(); ++i)
        {
            Instance in;
            if (!instanceByName(names.at(i), &in))
                continue;
            if (in.legacy || !in.ingame)
                continue;
            if (in.inbattle)
            {
                busy = true;
                continue;
            }
            if (in.script.name == tgtName)
                continue;
            ports.append(in.guiport);
        }

        if (busy)
        {
            logMsg(QStringLiteral("自动换脚本：%1 队列有人战斗，本轮跳过").arg(qid));
            continue;
        }
        if (ports.isEmpty())
        {
            m_autoScript.insert(qid, tgtName);
            m_autoAt.insert(qid, now);
            continue;
        }

        QJsonObject p;
        p.insert(QStringLiteral("path"), tgt);
        p.insert(QStringLiteral("delay"), 1500);
        m_autoInFlight = true;
        m_hub->enqueueActions(ports, QStringLiteral("load"), p);
        m_autoScript.insert(qid, tgtName);
        m_autoAt.insert(qid, now);

        logMsg(QStringLiteral("自动换脚本：%1 队列最低 Lv%2 → %3（%4 个实例）")
                   .arg(qid == QStringLiteral("pet") ? QStringLiteral("练宠") : QStringLiteral("练级"))
                   .arg(lv)
                   .arg(tgtName)
                   .arg(ports.size()));
    }

    m_inAuto = false;
}

// ==================================================================
// 阶段规则界面
// ==================================================================
void ManagerWindow::rebuildRules(const QString &qid)
{
    QueueView *v = m_queues.value(qid);
    if (!v || !v->ruleLayout)
        return;

    while (QLayoutItem *it = v->ruleLayout->takeAt(0))
    {
        if (QWidget *w = it->widget())
            w->deleteLater();
        delete it;
    }

    const QVector<Rule> rules = m_rules.value(qid);
    for (int i = 0; i < rules.size(); ++i)
    {
        QWidget *row = new QWidget(v->sec ? v->sec->content() : 0);
        QHBoxLayout *h = new QHBoxLayout(row);
        h->setContentsMargins(0, 0, 0, 0);
        h->setSpacing(4);

        h->addWidget(new QLabel(QStringLiteral("最低等级 ≤"), row));

        QSpinBox *sp = new QSpinBox(row);
        sp->setRange(1, 200);
        sp->setValue(rules.at(i).maxLevel);
        sp->setFixedWidth(70);
        h->addWidget(sp);

        h->addWidget(new QLabel(QStringLiteral("→ 脚本"), row));

        QComboBox *cb = new QComboBox(row);
        cb->addItem(QStringLiteral("（未选择）"), QString());
        for (int k = 0; k < m_scripts.size(); ++k)
            cb->addItem(QFileInfo(m_scripts.at(k)).fileName(), m_scripts.at(k));

        int cur = 0;
        for (int k = 0; k < cb->count(); ++k)
        {
            if (cb->itemData(k).toString() == rules.at(i).script)
            {
                cur = k;
                break;
            }
        }
        cb->setCurrentIndex(cur);
        cb->setMinimumWidth(240);
        h->addWidget(cb, 1);

        QToolButton *del = new QToolButton(row);
        del->setText(QStringLiteral("删除"));
        h->addWidget(del);

        v->ruleLayout->addWidget(row);

        connect(sp, static_cast<void (QSpinBox::*)(int)>(&QSpinBox::valueChanged),
                this, [this, qid, i](int val) {
                    if (i < m_rules[qid].size())
                    {
                        m_rules[qid][i].maxLevel = val;
                        updateBadges();
                        saveState();
                    }
                });

        connect(cb, static_cast<void (QComboBox::*)(int)>(&QComboBox::currentIndexChanged),
                this, [this, qid, i, cb](int) {
                    if (i < m_rules[qid].size())
                    {
                        m_rules[qid][i].script = cb->currentData().toString();
                        updateBadges();
                        saveState();
                    }
                });

        connect(del, &QToolButton::clicked, this, [this, qid, i]() {
            if (i < m_rules[qid].size())
                m_rules[qid].removeAt(i);
            rebuildRules(qid);
            updateBadges();
            saveState();
        });
    }
}

// ==================================================================
// 脚本目录
// ==================================================================
void ManagerWindow::reloadScripts()
{
    m_scripts.clear();

    if (m_scriptRoot.isEmpty())
    {
        logMsg(QStringLiteral("还没设置「脚本目录」，点上方按钮选 CGAssistantJS 的 leo 目录"));
        return;
    }

    QDir dir(m_scriptRoot);
    if (!dir.exists())
    {
        logMsg(QStringLiteral("脚本目录不存在：%1").arg(m_scriptRoot));
        return;
    }

    QDirIterator it(m_scriptRoot, QStringList() << QStringLiteral("*.js"),
                    QDir::Files, QDirIterator::Subdirectories);
    while (it.hasNext())
        m_scripts.append(it.next());

    m_scripts.sort();
    logMsg(QStringLiteral("脚本目录 %1，共 %2 个脚本").arg(m_scriptRoot).arg(m_scripts.size()));
}

void ManagerWindow::refreshScriptCombos()
{
    const QStringList ids = m_queues.keys();
    for (int qi = 0; qi < ids.size(); ++qi)
    {
        QueueView *v = m_queues.value(ids.at(qi));
        if (!v || !v->scriptSel)
            continue;

        const QString old = v->scriptSel->currentData().toString();
        v->scriptSel->clear();
        v->scriptSel->addItem(QStringLiteral("（选脚本）"), QString());
        for (int k = 0; k < m_scripts.size(); ++k)
            v->scriptSel->addItem(QFileInfo(m_scripts.at(k)).fileName(), m_scripts.at(k));

        for (int k = 0; k < v->scriptSel->count(); ++k)
        {
            if (v->scriptSel->itemData(k).toString() == old)
            {
                v->scriptSel->setCurrentIndex(k);
                break;
            }
        }
    }
}

// ==================================================================
// 轮询 / 回执
// ==================================================================
void ManagerWindow::onAutoRefreshTick()
{
    if (!m_autoRefresh->isChecked())
        return;

    if (m_hub->instances().isEmpty())
        m_hub->fullScan();
    else
        m_hub->refreshKnown();
}

void ManagerWindow::onSlowScan()
{
    m_hub->fullScan();
}

void ManagerWindow::onListChanged()
{
    refreshTable();
    refreshQueues();
    updateBadges();
    runAuto();
}

void ManagerWindow::onActionDone(int port, bool ok, const QString &msg)
{
    logMsg(QStringLiteral("[%1] %2：%3")
               .arg(port)
               .arg(ok ? QStringLiteral("成功") : QStringLiteral("失败"))
               .arg(msg));

    if (m_autoInFlight)
    {
        if (ok)
        {
            m_autoFailCount = 0;
            m_autoInFlight = false;
        }
        else
        {
            ++m_autoFailCount;
            if (m_autoFailCount >= 3)
            {
                m_autoFailCount = 0;
                m_autoInFlight = false;
                const QStringList ids = QStringList() << QStringLiteral("pet") << QStringLiteral("lv");
                for (int i = 0; i < ids.size(); ++i)
                {
                    QueueView *v = m_queues.value(ids.at(i));
                    if (v && v->autoChk && v->autoChk->isChecked())
                    {
                        v->autoChk->setChecked(false);
                        m_auto.insert(ids.at(i), false);
                    }
                }
                saveState();
                logMsg(QStringLiteral("自动换脚本连续失败 3 次，已自动关闭（查一下脚本路径和 CGA 是否在游戏里）"));
            }
        }
    }
}

void ManagerWindow::onLogLine(const QString &text)
{
    logMsg(text);
}

void ManagerWindow::logMsg(const QString &text)
{
    if (!m_log)
        return;
    const QString ts = QDateTime::currentDateTime().toString(QStringLiteral("HH:mm:ss"));
    m_log->appendPlainText(QStringLiteral("%1  %2").arg(ts).arg(text));
}

// ==================================================================
// 存盘
// ==================================================================
void ManagerWindow::saveState()
{
    QJsonObject root;

    QStringList ids;
    ids << QStringLiteral("pet") << QStringLiteral("lv") << QStringLiteral("chore");

    QJsonObject qs;
    for (int i = 0; i < ids.size(); ++i)
    {
        const QString id = ids.at(i);
        const QStringList names = m_qnames.value(id);

        QJsonArray arr;
        for (int k = 0; k < names.size(); ++k)
            arr.append(names.at(k));
        qs.insert(id, arr);
    }
    root.insert(QStringLiteral("queues"), qs);

    QJsonObject rs;
    const QStringList rids = QStringList() << QStringLiteral("pet") << QStringLiteral("lv");
    for (int i = 0; i < rids.size(); ++i)
    {
        const QVector<Rule> rules = m_rules.value(rids.at(i));
        QJsonArray arr;
        for (int k = 0; k < rules.size(); ++k)
        {
            QJsonObject o;
            o.insert(QStringLiteral("max"), rules.at(k).maxLevel);
            o.insert(QStringLiteral("script"), rules.at(k).script);
            arr.append(o);
        }
        rs.insert(rids.at(i), arr);
    }
    root.insert(QStringLiteral("rules"), rs);

    QJsonObject au;
    for (int i = 0; i < rids.size(); ++i)
        au.insert(rids.at(i), m_auto.value(rids.at(i), true));
    root.insert(QStringLiteral("auto"), au);

    QJsonObject co;
    const QList<QString> ckeys = m_collapsed.keys();
    for (int i = 0; i < ckeys.size(); ++i)
        co.insert(ckeys.at(i), m_collapsed.value(ckeys.at(i)));
    root.insert(QStringLiteral("collapsed"), co);

    root.insert(QStringLiteral("scriptRoot"), m_scriptRoot);

    QFile f(statePath());
    if (!f.open(QIODevice::WriteOnly | QIODevice::Truncate))
        return;
    f.write(QJsonDocument(root).toJson(QJsonDocument::Indented));
    f.close();
}

void ManagerWindow::loadState()
{
    m_auto.insert(QStringLiteral("pet"), true);
    m_auto.insert(QStringLiteral("lv"), true);
    m_collapsed.insert(QStringLiteral("pet"), false);
    m_collapsed.insert(QStringLiteral("lv"), false);
    m_collapsed.insert(QStringLiteral("chore"), false);
    m_collapsed.insert(QStringLiteral("log"), false);

    QFile f(statePath());
    if (!f.open(QIODevice::ReadOnly))
    {
        if (m_scriptRoot.isEmpty())
            m_scriptRoot = QCoreApplication::applicationDirPath();
        return;
    }

    const QJsonObject root = QJsonDocument::fromJson(f.readAll()).object();
    f.close();

    const QJsonObject qs = root.value(QStringLiteral("queues")).toObject();
    const QStringList ids = qs.keys();
    for (int i = 0; i < ids.size(); ++i)
    {
        QStringList names;
        const QJsonArray arr = qs.value(ids.at(i)).toArray();
        for (int k = 0; k < arr.size(); ++k)
            names.append(arr.at(k).toString());
        m_qnames.insert(ids.at(i), names);
    }

    const QJsonObject rs = root.value(QStringLiteral("rules")).toObject();
    const QStringList rids = rs.keys();
    for (int i = 0; i < rids.size(); ++i)
    {
        QVector<Rule> rules;
        const QJsonArray arr = rs.value(rids.at(i)).toArray();
        for (int k = 0; k < arr.size(); ++k)
        {
            const QJsonObject o = arr.at(k).toObject();
            Rule r;
            r.maxLevel = o.value(QStringLiteral("max")).toInt();
            r.script = o.value(QStringLiteral("script")).toString();
            rules.append(r);
        }
        m_rules.insert(rids.at(i), rules);
    }

    const QJsonObject au = root.value(QStringLiteral("auto")).toObject();
    const QStringList akeys = au.keys();
    for (int i = 0; i < akeys.size(); ++i)
        m_auto.insert(akeys.at(i), au.value(akeys.at(i)).toBool(true));

    const QJsonObject co = root.value(QStringLiteral("collapsed")).toObject();
    const QStringList ckeys = co.keys();
    for (int i = 0; i < ckeys.size(); ++i)
        m_collapsed.insert(ckeys.at(i), co.value(ckeys.at(i)).toBool(false));

    m_scriptRoot = root.value(QStringLiteral("scriptRoot")).toString();
    if (m_scriptRoot.isEmpty())
        m_scriptRoot = QCoreApplication::applicationDirPath();

    // 应用到控件
    const QStringList qids = QStringList() << QStringLiteral("pet") << QStringLiteral("lv")
                                           << QStringLiteral("chore");
    for (int i = 0; i < qids.size(); ++i)
    {
        QueueView *v = m_queues.value(qids.at(i));
        if (!v)
            continue;
        if (v->autoChk)
            v->autoChk->setChecked(m_auto.value(qids.at(i), true));
        if (v->sec)
            v->sec->setCollapsed(m_collapsed.value(qids.at(i), false));
    }
}

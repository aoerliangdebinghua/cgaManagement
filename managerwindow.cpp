#include "managerwindow.h"
#include "cgahub.h"
#include "widgets.h"

#include <QVBoxLayout>
#include <QHBoxLayout>
#include <QGridLayout>
#include <QLabel>
#include <QPushButton>
#include <QToolButton>
#include <QMenu>
#include <QAction>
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
static const int kColGid = 3;
static const int kColLine = 4;
static const int kColName = 5;
static const int kColLv = 6;
static const int kColPet = 7;
static const int kColPetLv = 8;
static const int kColTeam = 9;
static const int kColMap = 10;
static const int kColScript = 11;
static const int kColAction = 12;
static const int kColCount = 13;

static QString statePath()
{
    return QCoreApplication::applicationDirPath() + QStringLiteral("/manager-state.json");
}

static QPushButton *mkSmallBtn(QWidget *parent, const QString &text)
{
    QPushButton *b = new QPushButton(text, parent);
    b->setFixedHeight(22);
    b->setFocusPolicy(Qt::NoFocus);
    QFont f = b->font();
    f.setPointSize(8);
    b->setFont(f);
    b->setStyleSheet(QStringLiteral("QPushButton{padding:0 5px;}"));
    return b;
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
    setWindowTitle(QStringLiteral("CGA 多开管理器 v1.2"));
    resize(1400, 940);
    setMinimumSize(1080, 680);

    m_hub = new CgaHub(this);
    connect(m_hub, &CgaHub::listChanged, this, &ManagerWindow::onListChanged);
    connect(m_hub, &CgaHub::actionDone, this, &ManagerWindow::onActionDone);
    connect(m_hub, &CgaHub::logLine, this, &ManagerWindow::onLogLine);

    m_optTimer = new QTimer(this);
    m_optTimer->setSingleShot(true);
    m_optTimer->setInterval(250);
    connect(m_optTimer, &QTimer::timeout, this, &ManagerWindow::pushQueueScriptOptions);

    // 定时器要先配好再读盘：loadState() 会把用户存下来的刷新间隔设进来
    m_fastTimer.setInterval(1000);
    connect(&m_fastTimer, &QTimer::timeout, this, &ManagerWindow::onAutoRefreshTick);
    m_slowTimer.setInterval(60000);
    connect(&m_slowTimer, &QTimer::timeout, this, &ManagerWindow::onSlowScan);

    buildUi();
    loadState();
    reloadScripts();
    refreshScriptCombos();
    rebuildRules(QStringLiteral("lv"));

    refreshTable();
    refreshQueues();
    updateBadges();

    m_fastTimer.start();
    m_slowTimer.start();

    if (!m_savedPorts.isEmpty())
    {
        const QList<int> known = m_savedPorts;
        QTimer::singleShot(120, this, [this, known]() { m_hub->refreshPorts(known); });
    }
    QTimer::singleShot(1500, this, [this]() { m_hub->fullScan(); });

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

    const QStringList ids = QStringList() << QStringLiteral("lv")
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
    m_autoRefresh = new QCheckBox(QStringLiteral("自动刷新"), bar);
    m_autoRefresh->setChecked(true);

    m_intervalSel = new QComboBox(bar);
    m_intervalSel->addItem(QStringLiteral("0.2 秒"), 200);
    m_intervalSel->addItem(QStringLiteral("0.5 秒"), 500);
    m_intervalSel->addItem(QStringLiteral("1 秒"), 1000);
    m_intervalSel->addItem(QStringLiteral("2 秒"), 2000);
    m_intervalSel->addItem(QStringLiteral("3 秒"), 3000);
    m_intervalSel->setCurrentIndex(2);
    m_intervalSel->setToolTip(QStringLiteral(
        "刷新界面里已发现实例的间隔（只对已知端口读状态，不重新扫端口）。\n"
        "0.2~0.5 秒接近实时；实例多（20 个以上）或机器慢时用 1~2 秒更稳。"));

    QPushButton *diagBtn = new QPushButton(QStringLiteral("自检端口…"), bar);
    diagBtn->setToolTip(QStringLiteral("输入一个端口，检查 TCP 能不能连、HTTP 返回什么，用来定位「读不出数据」"));

    QPushButton *dirBtn = new QPushButton(QStringLiteral("脚本目录…"), bar);

    m_status = new QLabel(QStringLiteral("就绪"), bar);
    m_status->setStyleSheet(QStringLiteral("color:#555;"));

    h->addWidget(scanBtn);
    h->addWidget(reloadBtn);
    h->addWidget(m_autoRefresh);
    h->addWidget(m_intervalSel);
    h->addWidget(diagBtn);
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
    connect(m_intervalSel, static_cast<void (QComboBox::*)(int)>(&QComboBox::currentIndexChanged),
            this, [this](int) {
        const int ms = m_intervalSel->currentData().toInt();
        m_fastTimer.setInterval(ms > 0 ? ms : 1000);
        saveState();
    });
    connect(diagBtn, &QPushButton::clicked, this, [this]() {
        bool ok = false;
        const int port = QInputDialog::getInt(this, QStringLiteral("自检端口"),
                                              QStringLiteral("CGA 的 GUI 端口（14396~15395）："),
                                              14396, 1024, 65535, 1, &ok);
        if (ok)
            m_hub->diagnose(port);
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
          << QStringLiteral("子账号") << QStringLiteral("线路") << QStringLiteral("角色")
          << QStringLiteral("等级") << QStringLiteral("出战宠物") << QStringLiteral("宠等")
          << QStringLiteral("队伍") << QStringLiteral("地图") << QStringLiteral("脚本")
          << QStringLiteral("操作");
    m_table->setHorizontalHeaderLabels(heads);
    m_table->verticalHeader()->setVisible(false);
    m_table->setSelectionBehavior(QAbstractItemView::SelectRows);
    m_table->setSelectionMode(QAbstractItemView::ExtendedSelection);
    m_table->setEditTriggers(QAbstractItemView::NoEditTriggers);
    m_table->setAlternatingRowColors(true);
    m_table->horizontalHeader()->setStretchLastSection(true);
    for (int c = 0; c < kColCount; ++c)
    {
        if (c == kColGid || c == kColName || c == kColPet || c == kColMap || c == kColScript)
            m_table->horizontalHeader()->setSectionResizeMode(c, QHeaderView::Interactive);
        else
            m_table->horizontalHeader()->setSectionResizeMode(c, QHeaderView::ResizeToContents);
    }
    m_table->setColumnWidth(kColName, 110);
    m_table->setColumnWidth(kColPet, 120);
    m_table->setColumnWidth(kColMap, 170);
    m_table->setColumnWidth(kColScript, 190);
    m_table->setColumnWidth(kColGid, 130);
    m_table->horizontalHeader()->setSectionResizeMode(kColAction, QHeaderView::Fixed);
    m_table->setColumnWidth(kColAction, 268);
    m_table->verticalHeader()->setDefaultSectionSize(26);
    m_table->setMinimumHeight(230);
    cl->addWidget(m_table, 1);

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

    v->chkRestart = new QCheckBox(ops);
    v->chkRestart->setTristate(true);
    v->chkRestart->setToolTip(QStringLiteral(
        "换脚本之后要不要紧接着「重新载入并重启」（点一下循环三种状态）：\n"
        "空框   = 不重启，只换脚本\n"
        "方块   = 仅平时重启：不在战斗中才重启，战斗中会排队等打完\n"
        "对勾   = 含战斗重启：战斗中也直接重启"));
    v->chkRestart->setCheckState(Qt::PartiallyChecked);

    v->chkIdle = new QCheckBox(QStringLiteral("静止时自动重启"), ops);
    v->chkIdle->setToolTip(QStringLiteral("勾上后不立刻执行，等角色站住不动、且不在战斗里，再换脚本并重启（更安全，不容易卡住）"));

    v->idleSpin = new QSpinBox(ops);
    v->idleSpin->setRange(1, 120);
    v->idleSpin->setValue(5);
    v->idleSpin->setSuffix(QStringLiteral(" 秒"));
    v->idleSpin->setEnabled(false);

    QPushButton *doSel = new QPushButton(QStringLiteral("对选中执行"), ops);
    QPushButton *doAll = new QPushButton(QStringLiteral("对全队列执行"), ops);

    oh->addWidget(v->actSel);
    oh->addWidget(v->scriptSel, 1);
    oh->addWidget(new QLabel(QStringLiteral("线"), ops));
    oh->addWidget(v->lineSpin);
    oh->addWidget(v->delaySel);
    oh->addWidget(v->chkRestart);
    oh->addWidget(v->chkIdle);
    oh->addWidget(new QLabel(QStringLiteral("静止"), ops));
    oh->addWidget(v->idleSpin);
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
    connect(v->chkRestart, &QCheckBox::stateChanged, this, [this, v](int st) {
        if (st == Qt::Unchecked)
            v->chkRestart->setText(QStringLiteral("自动重启（关）"));
        else if (st == Qt::PartiallyChecked)
            v->chkRestart->setText(QStringLiteral("自动重启（仅平时）"));
        else
            v->chkRestart->setText(QStringLiteral("自动重启（含战斗）"));
        saveState();
        scheduleOptionsPush();   // 立刻同步到对应 CGA 的脚本页
    });
    v->chkRestart->setText(QStringLiteral("自动重启（仅平时）"));
    connect(v->chkIdle, &QCheckBox::toggled, this, [this, id, v](bool on) {
        v->idleSpin->setEnabled(on);
        if (on && v->chkRestart->checkState() == Qt::Unchecked)
            v->chkRestart->setCheckState(Qt::PartiallyChecked);   // 勾了静止重启，自动重启至少要「仅平时」
        saveState();
        scheduleOptionsPush();
    });
    connect(v->idleSpin, static_cast<void (QSpinBox::*)(int)>(&QSpinBox::valueChanged),
            this, [this](int) { saveState(); scheduleOptionsPush(); });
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

    // 只有在实例集合变化时才重建行与行内按钮；否则每 3 秒重建会吃掉点击
    const bool rebuild = (ports != m_rowPorts);

    m_table->setUpdatesEnabled(false);
    if (rebuild)
    {
        m_table->setRowCount(ports.size());
        m_rowPorts = ports;
        for (int r = 0; r < ports.size(); ++r)
            m_table->setCellWidget(r, kColAction, makeRowActions(ports.at(r)));
    }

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
        QTableWidgetItem *itGid = mkItem(in.account.gid.isEmpty()
                                             ? QStringLiteral("—")
                                             : in.account.gid);
        if (in.account.gid.isEmpty())
            itGid->setForeground(QColor(0x99, 0x99, 0x99));
        m_table->setItem(r, kColGid, itGid);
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
        const bool hasPet = !in.pet.name.isEmpty() && in.pet.out;
        m_table->setItem(r, kColPet, mkItem(hasPet ? in.pet.name
                                                   : QStringLiteral("（未出战）")));
        m_table->setItem(r, kColPetLv, mkItem(hasPet && in.pet.level > 0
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

    if (!keep.isEmpty() && m_table->selectionModel())
    {
        m_table->clearSelection();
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

        // 先把这一队列每一行要显示的文字算出来
        QStringList texts;
        const QStringList names = m_qnames.value(ids.at(qi));
        for (int i = 0; i < names.size(); ++i)
        {
            const QString name = names.at(i);
            Instance in;
            if (!instanceByName(name, &in))
            {
                texts.append(name + QStringLiteral("  （未找到实例）"));
                continue;
            }

            QString text = name;
            if (in.player.level > 0)
                text += QStringLiteral("  Lv%1").arg(in.player.level);
            if (!in.pet.name.isEmpty() && in.pet.out)
                text += QStringLiteral("  ·  %1 Lv%2").arg(in.pet.name).arg(in.pet.level);
            else
                text += QStringLiteral("  ·  未出战宠");
            if (in.player.line > 0)
                text += QStringLiteral("  ·  线%1").arg(in.player.line);

            if (in.script.name.isEmpty())
                text += QStringLiteral("  ·  脚本：未装载");
            else
                text += QStringLiteral("  ·  脚本：%1（%2）")
                            .arg(in.script.name,
                                 in.script.running ? QStringLiteral("运行中")
                                                   : QStringLiteral("已停止"));

            // CGA 脚本页自己的开关状态
            QString ar;
            if (in.script.autorestart <= 0)
                ar = QStringLiteral("关");
            else if (in.script.autorestart == 1)
                ar = QStringLiteral("仅平时");
            else
                ar = QStringLiteral("含战斗");
            text += QStringLiteral("  ·  自动重启：%1").arg(ar);
            if (in.script.freezestop)
                text += QStringLiteral("  ·  静止重启：%1秒").arg(in.script.freezeduration);
            else
                text += QStringLiteral("  ·  静止重启：关");

            if (in.inbattle)
                text += QStringLiteral("  [战斗中]");
            for (int k = 0; k < m_pending.size(); ++k)
            {
                if (m_pending.at(k).port == in.guiport)
                {
                    text += QStringLiteral("  [等静止]");
                    break;
                }
            }
            texts.append(text);
        }

        // 文字没变就完全不动（否则每 3 秒重建会把行尾按钮和选中状态冲掉）
        if (m_qtexts.value(ids.at(qi)) == texts && v->list->count() == texts.size())
            continue;

        QStringList keep;
        const QList<QListWidgetItem *> sel = v->list->selectedItems();
        for (int i = 0; i < sel.size(); ++i)
            keep.append(sel.at(i)->data(Qt::UserRole).toString());

        v->list->clear();

        for (int i = 0; i < texts.size(); ++i)
        {
            const QString name = names.at(i);
            QListWidgetItem *it = new QListWidgetItem(v->list);
            it->setData(Qt::UserRole, name);

            QWidget *row = new QWidget(v->list);
            QHBoxLayout *rh = new QHBoxLayout(row);
            rh->setContentsMargins(4, 0, 2, 0);
            rh->setSpacing(4);

            QLabel *lab = new QLabel(texts.at(i), row);
            lab->setAttribute(Qt::WA_TransparentForMouseEvents, true);   // 点文字仍然算选行
            QToolButton *out = new QToolButton(row);
            out->setText(QStringLiteral("移出"));
            out->setToolTip(QStringLiteral("把这个角色移出本队列"));
            out->setFixedHeight(20);
            out->setFocusPolicy(Qt::NoFocus);
            QFont of = out->font();
            of.setPointSize(8);
            out->setFont(of);
            out->setStyleSheet(QStringLiteral("QToolButton{padding:0 5px;}"));
            connect(out, &QToolButton::clicked, this,
                    [this, qid = ids.at(qi), name]() { removeNameFromQueue(qid, name); });

            rh->addWidget(lab, 1);
            rh->addWidget(out, 0);

            Instance in;
            if (!instanceByName(name, &in))
                lab->setStyleSheet(QStringLiteral("color:#999;"));
            v->list->setItemWidget(it, row);
            it->setSizeHint(row->sizeHint());
            if (keep.contains(name))
                it->setSelected(true);
        }

        m_qtexts.insert(ids.at(qi), texts);
    }
}

void ManagerWindow::removeNameFromQueue(const QString &qid, const QString &name)
{
    m_qnames[qid].removeAll(name);
    m_qtexts.remove(qid);
    refreshQueues();
    updateBadges();
    saveState();
    logMsg(QStringLiteral("%1 已移出 %2 队列").arg(name).arg(qid));
}

void ManagerWindow::updateBadges()
{
    const QStringList ids = QStringList() << QStringLiteral("lv");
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
        logMsg(QStringLiteral("先在总列表里选中角色，或者直接点行末的「入队」"));
        return;
    }

    for (int i = 0; i < names.size(); ++i)
        addNameToQueue(qid, names.at(i));

    m_qtexts.remove(qid);
    refreshQueues();
    updateBadges();
    saveState();
    logMsg(QStringLiteral("加入 %1 队列：%2 个角色").arg(qid).arg(names.size()));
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

    m_qtexts.remove(qid);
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
        m_qtexts.remove(qid);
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
    QStringList portNames;
    for (int i = 0; i < names.size(); ++i)
    {
        Instance in;
        if (!instanceByName(names.at(i), &in) || in.legacy)
            continue;
        ports.append(in.guiport);
        portNames.append(names.at(i));
    }
    if (ports.isEmpty())
    {
        logMsg(QStringLiteral("没有可下发的实例"));
        return;
    }

    const QString scriptPath = v->scriptSel->currentData().toString();
    if ((act == QStringLiteral("load") || act == QStringLiteral("restart")
         || act == QStringLiteral("start"))
        && scriptPath.isEmpty())
    {
        logMsg(QStringLiteral("先在上面选一个脚本（脚本列表来自「脚本目录」）"));
        return;
    }

    const int delay = v->delaySel->currentData().toInt();
    int restartMode = 0;
    if (v->chkRestart)
    {
        const Qt::CheckState st = v->chkRestart->checkState();
        restartMode = (st == Qt::Checked) ? 2 : (st == Qt::PartiallyChecked ? 1 : 0);
    }
    const bool alsoRestart = restartMode > 0;
    const bool onlyIdleState = (restartMode == 1);   // 仅平时：战斗中不重启
    const bool idleWait = v->chkIdle && v->chkIdle->isChecked();
    const int idleSec = v->idleSpin ? v->idleSpin->value() : 5;

    // 同一批实例的旧排队先清掉
    for (int i = m_pending.size() - 1; i >= 0; --i)
    {
        if (ports.contains(m_pending.at(i).port))
            m_pending.removeAt(i);
    }

    // 需要排队的两种情形：
    //  a) 勾了「静止时自动重启」→ 全体等静止
    //  b) 「自动重启：仅平时」但有人正在战斗 → 这几个等战斗结束
    QVector<int> waitPorts;
    QStringList waitNames;
    QVector<int> nowPorts;
    for (int i = 0; i < ports.size(); ++i)
    {
        Instance in = m_hub->instanceByPort(ports.at(i));
        const bool needWait = idleWait || (onlyIdleState && in.inbattle);
        if (needWait)
        {
            waitPorts.append(ports.at(i));
            waitNames.append(portNames.at(i));
        }
        else
        {
            nowPorts.append(ports.at(i));
        }
    }

    if (!waitPorts.isEmpty())
    {
        const qint64 now = QDateTime::currentMSecsSinceEpoch();
        for (int i = 0; i < waitPorts.size(); ++i)
        {
            PendingOp op;
            op.port = waitPorts.at(i);
            op.name = waitNames.at(i);
            op.act = act;
            op.path = scriptPath;
            op.delay = delay;
            op.restart = alsoRestart;
            op.idleSec = idleWait ? idleSec : 0;      // 只在「静止时自动重启」才要求静止
            op.waitNoBattle = true;
            op.queuedAt = now;
            m_pending.append(op);
        }
        if (idleWait)
            logMsg(QStringLiteral("%1 个实例已排队：等角色静止 %2 秒、且不在战斗中，再执行「%3」")
                       .arg(waitPorts.size()).arg(idleSec).arg(act));
        else
            logMsg(QStringLiteral("%1 个实例正在战斗，已排队等打完再执行「%2」")
                       .arg(waitPorts.size()).arg(act));
        refreshQueues();
    }

    if (!nowPorts.isEmpty())
        runScriptOps(nowPorts, act, scriptPath, delay, alsoRestart);
    else if (waitPorts.isEmpty())
        logMsg(QStringLiteral("没有可下发的实例"));
}

// ==================================================================
// 脚本选项写回 CGA（自动重启 / 静止重启 / 静止秒数）
// ==================================================================
void ManagerWindow::scheduleOptionsPush()
{
    if (m_optMute || !m_optTimer)
        return;
    m_optTimer->start();   // 250ms 内的连续改动只发一次
}

void ManagerWindow::pushQueueScriptOptions()
{
    const QStringList ids = m_queues.keys();
    int sent = 0;

    for (int qi = 0; qi < ids.size(); ++qi)
    {
        QueueView *v = m_queues.value(ids.at(qi));
        if (!v || !v->chkRestart)
            continue;

        QVector<int> ports;
        const QStringList names = m_qnames.value(ids.at(qi));
        for (int i = 0; i < names.size(); ++i)
        {
            Instance in;
            if (!instanceByName(names.at(i), &in))
                continue;
            if (in.legacy)
                continue;      // 老版 CGA 没有这个接口
            ports.append(in.guiport);
        }
        if (ports.isEmpty())
            continue;

        const Qt::CheckState st = v->chkRestart->checkState();
        const int mode = (st == Qt::Checked) ? 2 : (st == Qt::PartiallyChecked ? 1 : 0);
        const bool fz = v->chkIdle && v->chkIdle->isChecked();
        // CGA 的静止时长只认 10~600 秒，管理器自己用 1~120，发给 CGA 前夹一下
        const int fd = qBound(10, v->idleSpin ? v->idleSpin->value() : 60, 600);

        m_hub->enqueueScriptOptions(ports, mode, fz, fd);
        sent += ports.size();
    }

    if (sent > 0)
    {
        logMsg(QStringLiteral("已把队列里的启动选项写回 %1 个 CGA").arg(sent));
        m_hub->refreshKnown();   // 马上回读一次，队列行跟着变
    }
}

void ManagerWindow::runScriptOps(const QVector<int> &ports, const QString &act,
                                 const QString &path, int delay, bool alsoRestart)
{
    if (ports.isEmpty())
        return;

    QJsonObject p;
    if (!path.isEmpty())
        p.insert(QStringLiteral("path"), path);
    p.insert(QStringLiteral("delay"), delay);
    m_hub->enqueueActions(ports, act, p);

    // 「自动重启」：换脚本之后紧接着重新载入并重启，避免只装载不运行
    if (alsoRestart && act != QStringLiteral("restart") && act != QStringLiteral("stop"))
    {
        QJsonObject p2;
        if (!path.isEmpty())
            p2.insert(QStringLiteral("path"), path);
        p2.insert(QStringLiteral("delay"), delay);
        m_hub->enqueueActions(ports, QStringLiteral("restart"), p2);
    }
}

void ManagerWindow::trackIdle()
{
    const QHash<int, Instance> &all = m_hub->instances();
    const qint64 now = QDateTime::currentMSecsSinceEpoch();

    QHash<int, Instance>::const_iterator it = all.constBegin();
    for (; it != all.constEnd(); ++it)
    {
        const Instance &in = it.value();
        const QString pos = QStringLiteral("%1:%2,%3").arg(in.mapname).arg(in.mapx).arg(in.mapy);
        IdleRec &rec = m_idle[it.key()];
        const bool reset = (rec.pos != pos) || rec.since == 0 || in.inbattle
                           || !in.ingame || in.mapname.isEmpty();
        if (reset)
        {
            rec.pos = pos;
            rec.since = now;
        }
    }

    const QList<int> keys = m_idle.keys();
    for (int i = 0; i < keys.size(); ++i)
    {
        if (!all.contains(keys.at(i)))
            m_idle.remove(keys.at(i));
    }
}

void ManagerWindow::processPending()
{
    if (m_pending.isEmpty())
        return;

    const qint64 now = QDateTime::currentMSecsSinceEpoch();
    for (int i = m_pending.size() - 1; i >= 0; --i)
    {
        const PendingOp op = m_pending.at(i);
        Instance in = m_hub->instanceByPort(op.port);

        if (in.guiport != op.port)   // 实例没了
        {
            m_pending.removeAt(i);
            logMsg(QStringLiteral("%1 已离线，取消排队").arg(op.name));
            continue;
        }
        if (!in.ingame || in.mapname.isEmpty())
            continue;                // 还在登录/切图，继续等
        if (in.inbattle)
        {
            if (now - op.queuedAt > 15LL * 60 * 1000)
            {
                m_pending.removeAt(i);
                logMsg(QStringLiteral("%1 一直在战斗，等太久已取消").arg(op.name));
            }
            continue;
        }

        if (op.idleSec <= 0)   // 只等「不在战斗」
        {
            m_pending.removeAt(i);
            logMsg(QStringLiteral("%1 战斗结束，执行「%2」").arg(op.name).arg(op.act));
            runScriptOps(QVector<int>() << op.port, op.act, op.path, op.delay, op.restart);
            continue;
        }

        const qint64 since = m_idle.value(op.port).since;
        if (since <= 0 || now - since < static_cast<qint64>(op.idleSec) * 1000)
        {
            if (now - op.queuedAt > 15LL * 60 * 1000)
            {
                m_pending.removeAt(i);
                logMsg(QStringLiteral("%1 一直没静止，等太久已取消").arg(op.name));
            }
            continue;
        }

        m_pending.removeAt(i);
        logMsg(QStringLiteral("%1 已静止 %2 秒，执行「%3」").arg(op.name).arg(op.idleSec).arg(op.act));
        runScriptOps(QVector<int>() << op.port, op.act, op.path, op.delay, op.restart);
    }
}

QWidget *ManagerWindow::makeRowActions(int port)
{
    QWidget *w = new QWidget(m_table);
    QHBoxLayout *h = new QHBoxLayout(w);
    h->setContentsMargins(2, 2, 2, 2);
    h->setSpacing(3);

    QToolButton *addBtn = new QToolButton(w);
    addBtn->setText(QStringLiteral("入队"));
    addBtn->setPopupMode(QToolButton::InstantPopup);
    addBtn->setFixedHeight(22);
    addBtn->setFocusPolicy(Qt::NoFocus);
    QFont af = addBtn->font();
    af.setPointSize(8);
    addBtn->setFont(af);
    addBtn->setStyleSheet(QStringLiteral("QToolButton{padding:0 5px;}"));
    QMenu *menu = new QMenu(addBtn);
    QAction *qLv = menu->addAction(QStringLiteral("加入练级队列"));
    QAction *qChore = menu->addAction(QStringLiteral("加入杂务队列"));
    menu->addSeparator();
    QAction *qOut = menu->addAction(QStringLiteral("移出所有队列"));
    addBtn->setMenu(menu);
    connect(qLv, &QAction::triggered, this, [this, port]() {
        addPortToQueue(port, QStringLiteral("lv"));
    });
    connect(qChore, &QAction::triggered, this, [this, port]() {
        addPortToQueue(port, QStringLiteral("chore"));
    });
    connect(qOut, &QAction::triggered, this, [this, port]() { removePortFromQueues(port); });
    h->addWidget(addBtn);

    QPushButton *bRe = mkSmallBtn(w, QStringLiteral("重载"));
    QPushButton *bStop = mkSmallBtn(w, QStringLiteral("停止"));
    QPushButton *bLine = mkSmallBtn(w, QStringLiteral("改线"));
    QPushButton *bOut = mkSmallBtn(w, QStringLiteral("登出"));
    connect(bRe, &QPushButton::clicked, this, [this, port]() { restartPort(port); });
    connect(bStop, &QPushButton::clicked, this, [this, port]() { stopPort(port); });
    connect(bLine, &QPushButton::clicked, this, [this, port]() { setLinePort(port); });
    connect(bOut, &QPushButton::clicked, this, [this, port]() { logoutPort(port); });
    h->addWidget(bRe);
    h->addWidget(bStop);
    h->addWidget(bLine);
    h->addWidget(bOut);
    h->addStretch(1);
    return w;
}

void ManagerWindow::restartPort(int port)
{
    Instance in = m_hub->instanceByPort(port);
    if (in.legacy)
    {
        logMsg(QStringLiteral("%1 是旧版 CGA，没有控制接口").arg(port));
        return;
    }
    QJsonObject p;
    p.insert(QStringLiteral("delay"), 1500);
    m_hub->enqueueActions(QVector<int>() << port, QStringLiteral("restart"), p);
    logMsg(QStringLiteral("%1（%2）：重新载入并重启当前脚本")
               .arg(in.player.name.isEmpty() ? QStringLiteral("—") : in.player.name)
               .arg(port));
}

void ManagerWindow::stopPort(int port)
{
    Instance in = m_hub->instanceByPort(port);
    if (in.legacy)
    {
        logMsg(QStringLiteral("%1 是旧版 CGA，没有控制接口").arg(port));
        return;
    }
    QJsonObject p;
    m_hub->enqueueActions(QVector<int>() << port, QStringLiteral("stop"), p);
    logMsg(QStringLiteral("%1（%2）：停止脚本")
               .arg(in.player.name.isEmpty() ? QStringLiteral("—") : in.player.name)
               .arg(port));
}

void ManagerWindow::setLinePort(int port)
{
    Instance in = m_hub->instanceByPort(port);
    if (in.legacy)
    {
        logMsg(QStringLiteral("%1 是旧版 CGA，没有控制接口").arg(port));
        return;
    }
    if (in.inbattle)
    {
        logMsg(QStringLiteral("%1 正在战斗，等战斗结束再改线").arg(in.player.name));
        return;
    }
    bool ok = false;
    const int line = QInputDialog::getInt(
        this, QStringLiteral("改线路"),
        QStringLiteral("%1 目标线路（改完自动重新登录）")
            .arg(in.player.name.isEmpty() ? QStringLiteral("该角色") : in.player.name),
        in.player.line > 0 ? in.player.line : 1, 1, 30, 1, &ok);
    if (!ok)
        return;
    QJsonObject p;
    p.insert(QStringLiteral("line"), line);
    p.insert(QStringLiteral("logout"), true);
    m_hub->enqueueSetAccount(QVector<int>() << port, p);
    logMsg(QStringLiteral("%1（%2）：改到 %3 线并重新登录")
               .arg(in.player.name.isEmpty() ? QStringLiteral("—") : in.player.name)
               .arg(port)
               .arg(line));
}

void ManagerWindow::logoutPort(int port)
{
    Instance in = m_hub->instanceByPort(port);
    if (in.legacy)
    {
        logMsg(QStringLiteral("%1 是旧版 CGA，没有控制接口").arg(port));
        return;
    }
    if (in.inbattle)
    {
        logMsg(QStringLiteral("%1 正在战斗，等战斗结束再登出").arg(in.player.name));
        return;
    }
    QJsonObject p;
    p.insert(QStringLiteral("logout"), true);
    m_hub->enqueueSetAccount(QVector<int>() << port, p);
    logMsg(QStringLiteral("%1（%2）：登出").arg(in.player.name).arg(port));
}

void ManagerWindow::addPortToQueue(int port, const QString &qid)
{
    Instance in = m_hub->instanceByPort(port);
    if (in.player.name.isEmpty())
    {
        logMsg(QStringLiteral("%1 还没读到角色名，等它进到游戏里再试").arg(port));
        return;
    }
    addNameToQueue(qid, in.player.name);
    m_qtexts.remove(qid);
    refreshQueues();
    updateBadges();
    saveState();
    logMsg(QStringLiteral("%1 → %2 队列").arg(in.player.name).arg(qid));
}

void ManagerWindow::removePortFromQueues(int port)
{
    Instance in = m_hub->instanceByPort(port);
    if (in.player.name.isEmpty())
        return;
    const QStringList ids = m_qnames.keys();
    for (int i = 0; i < ids.size(); ++i)
        m_qnames[ids.at(i)].removeAll(in.player.name);
    m_qtexts.clear();
    refreshQueues();
    updateBadges();
    saveState();
    logMsg(QStringLiteral("%1 已移出所有队列").arg(in.player.name));
}

void ManagerWindow::addNameToQueue(const QString &qid, const QString &name)
{
    QStringList others;
    others << QStringLiteral("lv") << QStringLiteral("chore");
    others.removeAll(qid);
    for (int k = 0; k < others.size(); ++k)
        m_qnames[others.at(k)].removeAll(name);

    QStringList &mine = m_qnames[qid];
    if (!mine.contains(name))
        mine.append(name);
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
        const bool hasPet = !in.pet.name.isEmpty() && in.pet.out && in.pet.level > 0;

        if (in.player.level <= 0)
        {
            ++skipped;
            continue;
        }
        lv = in.player.level;
        if (hasPet && in.pet.level < lv)
            lv = in.pet.level;   // 高级人物带低级宠，按宠算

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

    const QString qid = QStringLiteral("lv");

    // 诊断信息只在内容变化时打一次，避免每 3 秒刷屏
    QString diag;
    do
    {
        if (!m_auto.value(qid, true))
        {
            diag = QStringLiteral("阶段规则：练级队列的「自动换脚本」没勾上");
            break;
        }
        const QVector<Rule> rules = m_rules.value(qid);
        if (rules.isEmpty())
        {
            diag = QStringLiteral("阶段规则：一档都没有，先点「添加一档」并选脚本");
            break;
        }
        bool anyScript = false;
        for (int i = 0; i < rules.size(); ++i)
        {
            if (!rules.at(i).script.isEmpty())
            {
                anyScript = true;
                break;
            }
        }
        if (!anyScript)
        {
            diag = QStringLiteral("阶段规则：%1 档都还没选脚本").arg(rules.size());
            break;
        }

        bool ok = false;
        QString why;
        const int lv = queueMinLevel(qid, &ok, &why);
        if (!ok)
        {
            diag = QStringLiteral("阶段规则：%1").arg(why);
            break;
        }

        const QString tgt = targetScript(qid, lv);
        if (tgt.isEmpty())
        {
            int maxCap = 0;
            for (int i = 0; i < rules.size(); ++i)
                maxCap = qMax(maxCap, rules.at(i).maxLevel);
            diag = QStringLiteral("阶段规则：最低 Lv%1 没命中任何一档（现有最高档 ≤%2）")
                       .arg(lv).arg(maxCap);
            break;
        }

        const QString tgtName = QFileInfo(tgt).fileName();
        const qint64 now = QDateTime::currentMSecsSinceEpoch();

        // 已经是这个脚本就什么都不做
        QVector<int> ports;
        QStringList portNames;
        int already = 0, skippedOff = 0, skippedBattle = 0;
        QueueView *v = m_queues.value(qid);
        int restartMode = 1;
        if (v && v->chkRestart)
        {
            const Qt::CheckState st = v->chkRestart->checkState();
            restartMode = (st == Qt::Checked) ? 2 : (st == Qt::PartiallyChecked ? 1 : 0);
        }

        const QStringList names = m_qnames.value(qid);
        for (int i = 0; i < names.size(); ++i)
        {
            Instance in;
            if (!instanceByName(names.at(i), &in))
            {
                ++skippedOff;
                continue;
            }
            if (in.legacy || !in.ingame)
            {
                ++skippedOff;
                continue;
            }
            if (in.script.name == tgtName)
            {
                ++already;
                continue;
            }
            if (in.inbattle && restartMode < 2)
            {
                ++skippedBattle;      // 只有「含战斗」才在战斗中直接换
                continue;
            }
            ports.append(in.guiport);
            portNames.append(names.at(i));
        }

        if (ports.isEmpty())
        {
            if (skippedBattle > 0 && already == 0)
                diag = QStringLiteral("阶段规则：%1 个角色正在战斗，等打完再换 %2")
                           .arg(skippedBattle).arg(tgtName);
            else if (already == 0 && skippedOff > 0)
                diag = QStringLiteral("阶段规则：队列里 %1 个角色没读到状态（未上线/未进游戏）")
                           .arg(skippedOff);
            break;
        }

        // 同一个目标脚本 60 秒内只下发一轮，防止来回刷
        if (m_autoScript.value(qid) == tgtName && now - m_autoAt.value(qid) < 60000)
            break;

        m_autoScript.insert(qid, tgtName);
        m_autoAt.insert(qid, now);

        // 换脚本一定让它跑起来：三态=关时先装载再启动；有重启设置时走「载入并重启」
        const bool alsoRestart = restartMode > 0;
        runScriptOps(ports, alsoRestart ? QStringLiteral("restart")
                                       : QStringLiteral("load"),
                     tgt, 1500, false);
        if (!alsoRestart)
        {
            QJsonObject p2;
            p2.insert(QStringLiteral("path"), tgt);
            p2.insert(QStringLiteral("delay"), 1500);
            m_hub->enqueueActions(ports, QStringLiteral("start"), p2);
        }

        logMsg(QStringLiteral("自动换脚本：练级队列最低 Lv%1 → %2（%3 个实例：%4%5）")
                   .arg(lv).arg(tgtName).arg(ports.size())
                   .arg(portNames.join(QStringLiteral("、")))
                   .arg(alsoRestart ? QStringLiteral("，载入并重启")
                                    : QStringLiteral("，载入后启动")));
        m_autoFailCount = 0;
    } while (false);

    if (!diag.isEmpty() && diag != m_autoLastDiag)
    {
        m_autoLastDiag = diag;
        logMsg(diag);
    }
    else if (diag.isEmpty())
    {
        m_autoLastDiag.clear();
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
                        runAuto();
                    }
                });

        connect(cb, static_cast<void (QComboBox::*)(int)>(&QComboBox::currentIndexChanged),
                this, [this, qid, i, cb](int) {
                    if (i < m_rules[qid].size())
                    {
                        m_rules[qid][i].script = cb->currentData().toString();
                        updateBadges();
                        saveState();
                        runAuto();
                    }
                });

        connect(del, &QToolButton::clicked, this, [this, qid, i]() {
            if (i < m_rules[qid].size())
                m_rules[qid].removeAt(i);
            rebuildRules(qid);
            updateBadges();
            saveState();
            runAuto();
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
    trackIdle();
    refreshTable();
    refreshQueues();
    updateBadges();
    runAuto();
    processPending();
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
                const QStringList ids = QStringList() << QStringLiteral("lv");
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
    if (m_loadingState)
        return;      // 读盘过程中的程序化改动不要反写文件

    QJsonObject root;

    QStringList ids;
    ids << QStringLiteral("lv") << QStringLiteral("chore");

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
    const QStringList rids = QStringList() << QStringLiteral("lv");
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

    QJsonObject qo;
    const QList<QString> okeys = m_queues.keys();
    for (int i = 0; i < okeys.size(); ++i)
    {
        QueueView *v = m_queues.value(okeys.at(i));
        if (!v || !v->chkRestart)
            continue;
        QJsonObject o;
        const Qt::CheckState st = v->chkRestart->checkState();
        o.insert(QStringLiteral("restart"),
                 st == Qt::Checked ? 2 : (st == Qt::PartiallyChecked ? 1 : 0));
        o.insert(QStringLiteral("idle"), v->chkIdle->isChecked());
        o.insert(QStringLiteral("idleSec"), v->idleSpin->value());
        qo.insert(okeys.at(i), o);
    }
    root.insert(QStringLiteral("qopts"), qo);

    root.insert(QStringLiteral("scriptRoot"), m_scriptRoot);
    QJsonArray ports;
    {
        const QList<int> ks = m_hub->instances().keys();
        for (int i = 0; i < ks.size(); ++i)
            ports.append(ks.at(i));
    }
    root.insert(QStringLiteral("ports"), ports);

    root.insert(QStringLiteral("refreshMs"),
                m_intervalSel ? m_intervalSel->currentData().toInt() : 1000);

    QFile f(statePath());
    if (!f.open(QIODevice::WriteOnly | QIODevice::Truncate))
        return;
    f.write(QJsonDocument(root).toJson(QJsonDocument::Indented));
    f.close();
}

void ManagerWindow::loadState()
{
    m_optMute = true;        // 读盘时程序化改控件，不要顺手把 CGA 的设置改掉
    m_loadingState = true;
    m_auto.insert(QStringLiteral("lv"), true);
    m_collapsed.insert(QStringLiteral("lv"), false);
    m_collapsed.insert(QStringLiteral("chore"), false);
    m_collapsed.insert(QStringLiteral("log"), false);

    QFile f(statePath());
    if (!f.open(QIODevice::ReadOnly))
    {
        if (m_scriptRoot.isEmpty())
            m_scriptRoot = QCoreApplication::applicationDirPath();
        m_optMute = false;
        m_loadingState = false;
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

    m_savedPorts.clear();
    {
        const QJsonArray arr = root.value(QStringLiteral("ports")).toArray();
        for (int i = 0; i < arr.size(); ++i)
            m_savedPorts.append(arr.at(i).toInt());
    }

    if (m_intervalSel)
    {
        const int ms = root.value(QStringLiteral("refreshMs")).toInt(1000);
        int idx = m_intervalSel->findData(ms > 0 ? ms : 1000);
        if (idx < 0)
            idx = 2;
        m_intervalSel->setCurrentIndex(idx);
        m_fastTimer.setInterval(m_intervalSel->currentData().toInt());
    }

    m_scriptRoot = root.value(QStringLiteral("scriptRoot")).toString();
    if (m_scriptRoot.isEmpty())
        m_scriptRoot = QCoreApplication::applicationDirPath();

    // 应用到控件
    const QJsonObject qo = root.value(QStringLiteral("qopts")).toObject();
    const QStringList qids = QStringList() << QStringLiteral("lv")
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

        if (v->chkRestart)
        {
            const QJsonObject o = qo.value(qids.at(i)).toObject();
            const QJsonValue rv = o.value(QStringLiteral("restart"));
            int mode = rv.isBool() ? (rv.toBool() ? 2 : 0) : rv.toInt(1);
            if (mode < 0 || mode > 2)
                mode = 1;
            v->chkRestart->setCheckState(mode == 2 ? Qt::Checked
                                      : (mode == 1 ? Qt::PartiallyChecked : Qt::Unchecked));
            v->chkIdle->setChecked(o.value(QStringLiteral("idle")).toBool(false));
            const int sec = o.value(QStringLiteral("idleSec")).toInt(5);
            v->idleSpin->setValue(sec > 0 ? sec : 5);
            v->idleSpin->setEnabled(v->chkIdle->isChecked());
        }
    }

    m_optMute = false;
    m_loadingState = false;
}

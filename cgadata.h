#ifndef CGADATA_H
#define CGADATA_H

#include <QString>
#include <QStringList>
#include <QVector>
#include <QJsonObject>
#include <QJsonArray>
#include <QFileInfo>

// ------------------------------------------------------------------
// 一个 CGA 实例的运行态（字段与 /cga/GetStatus 一一对应）
// ------------------------------------------------------------------
struct PetInfo
{
    QString name;
    int level = 0;
    int hp = 0;
    int maxhp = 0;
    int mp = 0;
    int maxmp = 0;
    bool out = false;
};

struct PlayerInfo
{
    QString name;
    QString job;
    int level = 0;
    int hp = 0;
    int maxhp = 0;
    int mp = 0;
    int maxmp = 0;
    int gold = 0;
    int line = 0;
};

struct ScriptInfo
{
    QString path;
    QString name;      // 文件名（比较「是否已经是目标脚本」用）
    bool running = false;

    // CGA 脚本页自己的三个开关（GetStatus 里就带）
    int autorestart = 0;      // 0 关 / 1 仅普通状态 / 2 普通和战斗中
    bool freezestop = false;  // 静止时自动重启
    int freezeduration = 0;   // 静止多少秒算静止
};

struct AccountShort
{
    QString user;
    QString gid;
    QString serverText;
    int server = 0;
    bool autologin = false;
};

struct Instance
{
    int guiport = 0;
    int pid = 0;
    int gamepid = 0;
    int gameport = 0;

    bool online = false;      // 端口还在
    bool legacy = false;      // 旧版 CGAssistant（没有 GetStatus）
    bool attached = false;
    bool connected = false;
    bool ingame = false;
    bool inbattle = false;

    QString phase;            // 正常 / 战斗中 / 切图登录中 / 未附加 / 未进游戏 / 旧版接口

    QString mapname;
    int mapx = 0;
    int mapy = 0;

    PlayerInfo player;
    PetInfo pet;
    QVector<PetInfo> pets;

    int teamCount = 0;
    bool isLeader = false;
    QStringList roster;       // 队员名字（可能为空）

    AccountShort account;
    ScriptInfo script;
};

// ------------------------------------------------------------------
// 阶段规则：宠物/角色等级 <= maxLevel 时用 script
// ------------------------------------------------------------------
struct Rule
{
    int maxLevel = 0;
    QString script;
};

// ------------------------------------------------------------------
// JSON -> Instance
// ------------------------------------------------------------------
inline PetInfo parsePet(const QJsonObject &o)
{
    PetInfo p;
    p.name = o.value("name").toString();
    if (p.name.isEmpty())
        p.name = o.value("realname").toString();
    p.level = o.value("level").toInt();
    p.hp = o.value("hp").toInt();
    p.maxhp = o.value("maxhp").toInt();
    p.mp = o.value("mp").toInt();
    p.maxmp = o.value("maxmp").toInt();
    p.out = o.value("out").toBool();
    return p;
}

inline Instance parseInstance(int port, const QJsonObject &o)
{
    Instance inst;
    inst.guiport = port;
    inst.online = true;
    inst.pid = o.value("pid").toInt();
    inst.attached = o.value("attached").toBool();
    inst.gamepid = o.value("gamepid").toInt();
    inst.gameport = o.value("gameport").toInt();
    inst.connected = o.value("connected").toBool();
    inst.ingame = o.value("ingame").toBool();
    inst.inbattle = o.value("inbattle").toBool();
    inst.mapname = o.value("mapname").toString();
    inst.mapx = o.value("mapx").toInt();
    inst.mapy = o.value("mapy").toInt();

    const QJsonObject pl = o.value("player").toObject();
    inst.player.name = pl.value("name").toString();
    inst.player.job = pl.value("job").toString();
    inst.player.level = pl.value("level").toInt();
    inst.player.hp = pl.value("hp").toInt();
    inst.player.maxhp = pl.value("maxhp").toInt();
    inst.player.mp = pl.value("mp").toInt();
    inst.player.maxmp = pl.value("maxmp").toInt();
    inst.player.gold = pl.value("gold").toInt();
    inst.player.line = pl.value("line").toInt();

    inst.pet = parsePet(o.value("pet").toObject());
    const QJsonArray pets = o.value("pets").toArray();
    for (int i = 0; i < pets.size(); ++i)
        inst.pets.append(parsePet(pets.at(i).toObject()));

    const QJsonObject team = o.value("team").toObject();
    inst.teamCount = team.value("count").toInt();
    inst.isLeader = team.value("isleader").toBool();
    const QJsonArray roster = team.value("roster").toArray();
    for (int i = 0; i < roster.size(); ++i)
    {
        const QString n = roster.at(i).toObject().value("name").toString();
        if (!n.isEmpty())
            inst.roster.append(n);
    }

    const QJsonObject acc = o.value("account").toObject();
    inst.account.user = acc.value("user").toString();
    inst.account.gid = acc.value("gid").toString();
    inst.account.serverText = acc.value("serverText").toString();
    inst.account.server = acc.value("server").toInt();
    inst.account.autologin = acc.value("autologin").toBool();

    const QJsonObject sc = o.value("script").toObject();
    inst.script.path = sc.value("path").toString();
    inst.script.running = sc.value("running").toBool();
    inst.script.autorestart = sc.value("autorestart").toInt();
    inst.script.freezestop = sc.value("freezestop").toBool();
    inst.script.freezeduration = sc.value("freezeduration").toInt();
    if (!inst.script.path.isEmpty())
        inst.script.name = QFileInfo(inst.script.path).fileName();

    // 阶段文字（和监控页一致）
    const int ws = o.value("worldstatus").toInt();
    const int gs = o.value("gamestatus").toInt();
    if (inst.inbattle)
        inst.phase = QStringLiteral("战斗中");
    else if (ws == 9 && gs == 3)
        inst.phase = QStringLiteral("正常");
    else if (!inst.attached)
        inst.phase = QStringLiteral("未附加");
    else if (!inst.ingame)
        inst.phase = QStringLiteral("未进游戏");
    else
        inst.phase = QStringLiteral("切图/登录中");

    return inst;
}

#endif // CGADATA_H

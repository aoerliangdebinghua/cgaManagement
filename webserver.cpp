#include "webserver.h"
#include "managerwindow.h"

#include <QTcpServer>
#include <QTcpSocket>
#include <QTimer>
#include <QDateTime>
#include <QJsonDocument>
#include <QJsonObject>
#include <QJsonArray>
#include <QCryptographicHash>
#include <QRandomGenerator>
#include <QFile>
#include <QDir>
#include <QCoreApplication>
#include <QTextStream>
#include <QNetworkInterface>
#include <QUrl>

// ------------------------------------------------------------------
// 手机页面（内嵌，不依赖外网任何资源）
// ------------------------------------------------------------------
static const char *kPage = R"HTML(<!doctype html>
<html lang="zh-CN"><head>
<meta charset="utf-8">
<meta name="viewport" content="width=device-width,initial-scale=1,maximum-scale=1,user-scalable=no">
<title>CGA 多开管理器</title>
<style>
*{box-sizing:border-box;-webkit-tap-highlight-color:transparent}
body{margin:0;background:#eef0f3;color:#1f2328;font:13px/1.4 -apple-system,"Segoe UI","Microsoft YaHei",sans-serif}
header{position:sticky;top:0;z-index:20;background:#f7f8fa;border-bottom:1px solid #d6dae0;padding:6px 8px;display:flex;align-items:center;gap:6px;flex-wrap:wrap}
header b{font-size:14px;margin-right:2px}
button{font:inherit;color:#1f2328;background:#fff;border:1px solid #c3c9d1;border-radius:6px;padding:5px 8px}
button:active{background:#e6eaef}
button.p{background:#1f6feb;border-color:#1a62d0;color:#fff}
button.d{background:#fff0f0;border-color:#e0a0a0;color:#a30000}
button.s{padding:3px 6px;font-size:12px}
select,input{font:inherit;color:#1f2328;background:#fff;border:1px solid #c3c9d1;border-radius:6px;padding:4px 5px}
.tag{font-size:11px;padding:1px 6px;border-radius:9px;background:#e3e6ea;color:#57606a}
.tag.on{background:#dafbe1;color:#1a7f37}
.tag.warn{background:#fff1e0;color:#9a6700}
.tag.off{background:#fde8e8;color:#b42318}
main{padding:6px 8px 74px}
.sec{background:#fff;border:1px solid #d6dae0;border-radius:8px;margin-bottom:8px;overflow:hidden}
.sec>summary{list-style:none;cursor:pointer;padding:7px 10px;background:#fbfcfd;border-bottom:1px solid #e6e9ee;font-weight:600;display:flex;align-items:center;gap:6px}
.sec>summary::-webkit-details-marker{display:none}
.sec>summary:before{content:"▸";color:#8b949e}
details[open]>summary:before{content:"▾"}
.body{padding:6px 8px 10px}
.tw{overflow:auto;-webkit-overflow-scrolling:touch}
table{border-collapse:collapse;font-size:12px;white-space:nowrap}
th,td{border:1px solid #e6e9ee;padding:3px 6px;text-align:left}
th{background:#f2f4f7;position:sticky;top:0;z-index:1;font-weight:600}
td.opcell{padding:0;border-top:0;background:#fafbfc}
tr.bat td.opcell{background:#fffaf2}
.oprow{display:flex;gap:4px;align-items:center;padding:4px 6px;flex-wrap:wrap}
tr.bat td{background:#fffaf2}
.ops{display:flex;gap:5px;flex-wrap:wrap;align-items:center;margin-bottom:7px}
.ck{display:inline-flex;align-items:center;gap:4px;font-size:12px}
.chips{display:flex;gap:5px;flex-wrap:wrap;min-height:22px;margin-bottom:6px}
.chip{background:#f2f4f7;border:1px solid #d6dae0;border-radius:12px;padding:2px 6px;font-size:12px;display:inline-flex;gap:4px;align-items:center}
.chip i{cursor:pointer;color:#b42318;font-style:normal;font-weight:700}
.rules{border-top:1px dashed #e6e9ee;margin-top:6px;padding-top:6px}
.rules .h{display:flex;align-items:center;gap:6px;margin-bottom:5px;color:#57606a}
.rrow{display:flex;gap:5px;align-items:center;margin-bottom:4px;flex-wrap:wrap}
.sub{color:#57606a;font-size:12px}
#bar{position:fixed;left:0;right:0;bottom:0;z-index:20;background:#f7f8fa;border-top:1px solid #d6dae0;padding:6px 8px;display:flex;gap:6px;align-items:center}
#msg{position:fixed;left:8px;right:8px;bottom:52px;background:#1f6feb;color:#fff;padding:8px 10px;border-radius:8px;font-size:12px;display:none;z-index:30}
#msg.err{background:#b42318}
#login{max-width:340px;margin:14vh auto;padding:0 14px}
#login h2{font-size:16px}
.card{background:#fff;border:1px solid #d6dae0;border-radius:8px;padding:10px 12px;margin-bottom:8px}
.card input{width:100%;margin-bottom:8px}
</style></head><body>

<div id="login">
  <h2>CGA 多开管理器</h2>
  <div class="card">
    <div class="sub" style="margin-bottom:6px">输访问口令（电脑上点「网页控制…」里可看/改）</div>
    <input id="pwd" type="password" inputmode="numeric" placeholder="访问口令" autocomplete="current-password">
    <button class="p" style="width:100%" onclick="doLogin()">登录</button>
  </div>
</div>

<div id="app" style="display:none">
<header>
  <b>多开管理器</b>
  <span id="hcnt" class="tag">0 个实例</span>
  <span id="hweb" class="tag">网页</span>
  <button class="s" onclick="scan()">全量扫描</button>
  <button class="s" onclick="refreshNow()">立即刷新</button>
  <button class="s" onclick="doLogout()">退出</button>
</header>

<main>
  <details class="sec" open>
    <summary>总列表（所有运行中的 CGA）<span class="sub" id="tstamp"></span></summary>
    <div class="body"><div class="tw"><table id="tbl">
      <thead><tr><th>状态</th><th>端口</th><th>帐号</th><th>子账号</th><th>线路</th><th>角色</th>
      <th>等级</th><th>出战宠物</th><th>宠等</th><th>队伍</th><th>地图</th><th>脚本</th></tr></thead>
      <tbody id="tb"></tbody></table></div></div>
  </details>

  <details class="sec" open id="sec-lv">
    <summary>练级队列（按角色与出战宠物最低等级）</summary>
    <div class="body">
      <div class="ops" id="ops-lv"></div>
      <div class="chips" id="names-lv"></div>
      <div class="rules">
        <div class="h"><span>阶段规则（取队列内最低等级，命中最近的一档）</span>
          <button class="s" onclick="addRule()">添加一档</button></div>
        <div id="rules"></div>
        <div class="sub" id="ruleprev"></div>
        <button class="s p" style="margin-top:4px" onclick="saveRules()">保存并生效</button>
      </div>
    </div>
  </details>

  <details class="sec" open id="sec-chore">
    <summary>杂务队列（只做批量操作）</summary>
    <div class="body">
      <div class="ops" id="ops-chore"></div>
      <div class="chips" id="names-chore"></div>
    </div>
  </details>
</main>

<div id="bar">
  <span id="bartxt" class="sub" style="flex:1">只读</span>
  <button class="s p" id="unlockbtn" onclick="doUnlock()">允许操作</button>
</div>
</div>

<div id="msg"></div>

<script>
var S=null, unlocked=false, timer=null, busy=false;
var dirty={}, tblSig='', rulesLocal=null, rulesSig='', opsBuilt={};
function $(id){return document.getElementById(id)}
function esc(s){return String(s==null?'':s).replace(/[&<>"]/g,function(c){return {'&':'&amp;','<':'&lt;','>':'&gt;','"':'&quot;'}[c]})}
function toast(t,err){var m=$('msg');m.textContent=t;m.className=err?'err':'';m.style.display='block';clearTimeout(m._t);m._t=setTimeout(function(){m.style.display='none'},2600)}
async function api(path,body){
  var opt={method:body?'POST':'GET',headers:{'Content-Type':'application/json','X-Requested-With':'manage'},credentials:'same-origin'};
  if(body)opt.body=JSON.stringify(body);
  var r=await fetch(path,opt), j={};
  try{j=await r.json()}catch(e){}
  if(r.status===401){showLogin();throw new Error('未登录')}
  return j;
}
function showLogin(){$('login').style.display='block';$('app').style.display='none';if(timer){clearInterval(timer);timer=null}}
function showApp(){$('login').style.display='none';$('app').style.display='block';if(!timer)timer=setInterval(load,1000);load()}
async function doLogin(){
  var p=$('pwd').value.trim(); if(!p){toast('先输口令',1);return}
  var j=await api('/api/login',{pwd:p});
  if(j.ok){$('pwd').value='';showApp()}else toast(j.msg||'口令不对',1)
}
async function doLogout(){try{await api('/api/logout',{})}catch(e){};showLogin()}
async function doUnlock(){
  var p=prompt('再输一次口令，解锁 10 分钟操作');if(!p)return;
  var j=await api('/api/unlock',{pwd:p});
  if(j.ok){toast('已解锁 10 分钟');load()}else toast(j.msg||'解锁失败',1)
}
function needUnlock(){if(!unlocked){toast('先点右下「允许操作」解锁',1);return true}return false}

async function load(){
  if(busy)return; busy=true;
  try{
    var j=await api('/api/state');
    if(j.ok){S=j;unlocked=!!j.unlocked;render()}
  }catch(e){}
  busy=false;
}

function render(){
  if(!S)return;
  var list=S.instances||[];
  $('hcnt').textContent=list.length+' 个实例';
  $('hcnt').className='tag '+(list.length?'on':'off');
  $('hweb').textContent='端口 '+(S.webPort||'-');
  $('hweb').className='tag '+(S.webEnabled?'on':'off');
  $('tstamp').textContent=S.time||'';
  $('bartxt').textContent=unlocked?'已解锁操作权限（10 分钟）':'只读（点右边解锁才能改）';
  $('unlockbtn').textContent=unlocked?'已解锁':'允许操作';
  $('unlockbtn').className='s '+(unlocked?'':'p');

  // ---- 总列表 ----
  var sig=JSON.stringify(list);
  if(sig!==tblSig){
    tblSig=sig;
    var h='';
    for(var i=0;i<list.length;i++){
      var x=list[i];
      var st=x.legacy?'旧版':x.phase;
      var cls=x.legacy?'off':(x.inbattle?'warn':(x.phase==='正常'?'on':''));
      var team=x.team>1?((x.leader?'队长 ':'队员 ')+x.team+'人'):(x.team===1?'单人':'—');
      var mp=x.map?(x.map+((x.x||x.y)?(' ('+x.x+','+x.y+')'):'')):'—';
      var sc=x.script?(x.script+(x.running?' ●':' ○')):'—';
      h+='<tr'+(x.inbattle?' class="bat"':'')+'>'
        +'<td><span class="tag '+cls+'">'+esc(st)+'</span></td>'
        +'<td>'+x.port+'</td><td>'+esc(x.acc||'—')+'</td><td>'+esc(x.gid||'—')+'</td>'
        +'<td>'+(x.line>0?x.line:'—')+'</td><td><b>'+esc(x.name||'—')+'</b></td>'
        +'<td>'+(x.lv>0?x.lv:'—')+'</td><td>'+esc(x.pet||'（未出战）')+'</td>'
        +'<td>'+(x.petlv>0?x.petlv:'—')+'</td><td>'+esc(team)+'</td><td>'+esc(mp)+'</td>'
        +'<td>'+esc(sc)+'</td></tr>'
        +'<tr'+(x.inbattle?' class="bat"':'')+'><td colspan="12" class="opcell"><div class="oprow">'
        +'<button class="s" onclick="cmd(\'restart\','+x.port+')">重载</button>'
        +'<button class="s" onclick="cmd(\'stop\','+x.port+')">停止</button>'
        +'<button class="s" onclick="lineOf('+x.port+','+(x.line||1)+')">改线</button>'
        +'<button class="s d" onclick="cmd(\'logout\','+x.port+')">登出</button>'
        +'<select onchange="qadd('+x.port+',this.value);this.value=\'\'"><option value="">入队…</option>'
        +'<option value="lv">练级</option><option value="chore">杂务</option><option value="out">移出</option></select>'
        +'</div></td></tr>';
    }
    if(!h)h='<tr><td colspan="12" class="sub">没有实例：点「全量扫描」，并确认电脑上的 CGA 都在运行。</td></tr>';
    $('tb').innerHTML=h;
  }

  // ---- 两个队列 ----
  buildOps('lv'); buildOps('chore');
  applyOps('lv'); applyOps('chore');

  renderChips('lv'); renderChips('chore');
  renderRules();
}

function actsOptions(sel){
  var a=[['load','换脚本'],['restart','重新载入并重启'],['start','启动脚本'],['stop','停止脚本'],['line','换线路'],['logout','登出'],['remove','移出队列']];
  var h='';for(var i=0;i<a.length;i++)h+='<option value="'+a[i][0]+'"'+(sel===a[i][0]?' selected':'')+'>'+a[i][1]+'</option>';
  return h;
}
function scriptOptions(sel){
  var l=(S&&S.scripts)||[];var h='<option value="">（选脚本）</option>';
  for(var i=0;i<l.length;i++)h+='<option value="'+esc(l[i].path)+'"'+(sel===l[i].path?' selected':'')+'>'+esc(l[i].name)+'</option>';
  return h;
}
function delayOptions(sel){
  var d=[[0,'延迟 0'],[500,'延迟 0.5 秒'],[1500,'延迟 1.5 秒'],[3000,'延迟 3 秒']],h='';
  for(var i=0;i<d.length;i++)h+='<option value="'+d[i][0]+'"'+(sel===d[i][0]?' selected':'')+'>'+d[i][1]+'</option>';
  return h;
}
function buildOps(q){
  if(opsBuilt[q])return;
  var o=((S&&S.qopts)||{})[q]||{};
  var el=$('ops-'+q);
  el.innerHTML=
    '<select id="act-'+q+'" onchange="mkDirty(\''+q+'\')">'+actsOptions(o.act)+'</select>'
   +'<select id="script-'+q+'" onchange="mkDirty(\''+q+'\')" style="max-width:150px">'+scriptOptions(o.script)+'</select>'
   +'<span class="sub">线</span><input id="line-'+q+'" type="number" min="1" max="30" style="width:56px" onchange="mkDirty(\''+q+'\')">'
   +'<select id="delay-'+q+'" onchange="mkDirty(\''+q+'\')">'+delayOptions(o.delay)+'</select>'
   +'<select id="ar-'+q+'" onchange="qopt(\''+q+'\',\'restart\',parseInt(this.value,10))">'
     +'<option value="0">自动重启（关）</option><option value="1">自动重启（仅平时）</option><option value="2">自动重启（含战斗）</option></select>'
   +'<label class="ck"><input type="checkbox" id="idle-'+q+'" onchange="qopt(\''+q+'\',\'idle\',this.checked)">静止重启</label>'
   +'<input id="idleSec-'+q+'" type="number" min="1" max="120" style="width:56px" onchange="qopt(\''+q+'\',\'idleSec\',parseInt(this.value,10))"><span class="sub">秒</span>'
   +'<button class="s p" onclick="qrun(\''+q+'\')">对全队列执行</button>';
  opsBuilt[q]=1;
}
function mkDirty(q){dirty[q]=Date.now()}
function applyOps(q){
  var o=((S&&S.qopts)||{})[q]; if(!o)return;
  if(dirty[q]&&Date.now()-dirty[q]<8000)return;   // 用户正在调，别抢
  var a=$('act-'+q), s=$('script-'+q), l=$('line-'+q), d=$('delay-'+q),
      ar=$('ar-'+q), id=$('idle-'+q), ids=$('idleSec-'+q);
  if(a&&a.value!==o.act)a.value=o.act;
  if(s&&s.value!==o.script)s.value=o.script;
  if(l&&+l.value!==+o.line)l.value=o.line;
  if(d&&+d.value!==+o.delay)d.value=o.delay;
  if(ar&&+ar.value!==+o.restart)ar.value=o.restart;
  if(id&&id.checked!==!!o.idle)id.checked=!!o.idle;
  if(ids&&+ids.value!==+o.idleSec)ids.value=o.idleSec;
}
function renderChips(q){
  var names=((S&&S.queues)||{})[q]||[];
  var h='';
  for(var i=0;i<names.length;i++)
    h+='<span class="chip">'+esc(names[i])+' <i onclick="qdel(\''+q+'\',\''+esc(names[i])+'\')">×</i></span>';
  if(!names.length)h='<span class="sub">队列是空的</span>';
  $('names-'+q).innerHTML=h;
}
function renderRules(){
  var rules=((S&&S.rules)||{}).lv||[];
  var sig=JSON.stringify(rules);
  if(rulesLocal===null||sig!==rulesSig){
    rulesSig=sig; rulesLocal=JSON.parse(JSON.stringify(rules));
    drawRules();
  }
  var autoLv=((S&&S.auto)||{}).lv!==false;
  var txt;
  if(!autoLv)txt='当前：自动换脚本已关（规则只保存不自动执行）';
  else if(!S.lvminOk)txt='当前：'+(S.lvwhy||'—');
  else{
    var tgt=S.lvtarget||'';
    txt='当前：队列最低 Lv'+S.lvmin+' → '+(tgt?('脚本 '+tgt.split(/[\\/]/).pop()):'无匹配档位');
  }
  $('ruleprev').textContent=txt;
}
function drawRules(){
  var h='';
  for(var i=0;i<rulesLocal.length;i++){
    h+='<div class="rrow"><span class="sub">≤Lv</span>'
      +'<input type="number" min="1" max="200" style="width:64px" value="'+rulesLocal[i].max+'" onchange="rulesLocal['+i+'].max=parseInt(this.value,10)||1">'
      +'<select style="flex:1;min-width:150px" onchange="rulesLocal['+i+'].script=this.value">'+scriptOptions(rulesLocal[i].script)+'</select>'
      +'<button class="s d" onclick="delRule('+i+')">删</button></div>';
  }
  if(!rulesLocal.length)h='<div class="sub">还没有规则：点「添加一档」，例如 ≤Lv20 → 练级脚本，≤Lv60 → 另一个</div>';
  $('rules').innerHTML=h;
}
function addRule(){ if(!rulesLocal)rulesLocal=[]; rulesLocal.push({max:200,script:''}); drawRules(); }
function delRule(i){ rulesLocal.splice(i,1); drawRules(); }
async function saveRules(){
  if(needUnlock())return;
  var j=await api('/api/rules',{queue:'lv',rules:rulesLocal});
  toast(j.ok?'规则已保存并生效':'失败：'+(j.msg||''),!j.ok); load();
}

async function cmd(action,port,extra){
  if(needUnlock())return;
  if(action==='logout'||action==='stop'){if(!confirm('确定对端口 '+port+' 执行「'+action+'」？'))return}
  var j=await api('/api/cmd',Object.assign({action:action,ports:[port]},extra||{}));
  toast(j.ok?'已下发'+(j.msg?('（'+j.msg+'）'):''):'失败：'+(j.msg||''),!j.ok); load();
}
function lineOf(port,cur){
  var n=prompt('换成几线？(1-30)',cur||1); if(!n)return;
  cmd('line',port,{line:parseInt(n,10)});
}
async function qadd(port,q){
  if(!q)return; if(needUnlock())return;
  var b=(q==='out')?{op:'remove',queue:'lv',ports:[port]}:{op:'add',queue:q,ports:[port]};
  if(q==='out'){
    await api('/api/queue',{op:'remove',queue:'lv',ports:[port]});
    var r2=await api('/api/queue',{op:'remove',queue:'chore',ports:[port]});
    toast('已移出队列',false); load(); return;
  }
  var j=await api('/api/queue',b);
  toast(j.ok?'已加入'+(q==='lv'?'练级':'杂务')+'队列':'失败：'+(j.msg||''),!j.ok); load();
}
async function qdel(q,name){
  if(needUnlock())return;
  var j=await api('/api/queue',{op:'remove',queue:q,names:[name]});
  toast(j.ok?'已移出':'失败',!j.ok); load();
}
async function qopt(q,key,val){
  if(needUnlock())return;
  var b={queue:q}; b[key]=val;
  var j=await api('/api/qopts',b);
  toast(j.ok?'已同步到电脑上的管理器':'失败：'+(j.msg||''),!j.ok);
  load();
}
async function qrun(q){
  if(needUnlock())return;
  var b={queue:q,
    act:$('act-'+q).value,
    script:$('script-'+q).value,
    line:parseInt($('line-'+q).value||'1',10),
    delay:parseInt($('delay-'+q).value||'1500',10),
    restart:parseInt($('ar-'+q).value||'1',10),
    idle:$('idle-'+q).checked,
    idleSec:parseInt($('idleSec-'+q).value||'5',10)};
  var qn=(q==='lv'?'练级':'杂务');
  if(!confirm('对'+qn+'队列全部执行「'+$('act-'+q).selectedOptions[0].text+'」？'))return;
  var j=await api('/api/qrun',b);
  toast(j.ok?'已开始执行':'失败：'+(j.msg||''),!j.ok); dirty[q]=0; load();
}
async function scan(){
  if(needUnlock())return;
  var j=await api('/api/cmd',{action:'scan'});toast(j.ok?'开始全量扫描':'失败',!j.ok)
}
async function refreshNow(){
  var j=await api('/api/cmd',{action:'refresh'});toast(j.ok?'已刷新':'失败',!j.ok);load()
}
async function boot(){
  try{var j=await api('/api/state'); if(j.ok){S=j;unlocked=!!j.unlocked;showApp()}}catch(e){showLogin()}
}
boot();
</script></body></html>
)HTML";


WebServer::WebServer(ManagerWindow *win, QObject *parent)
    : QObject(parent), m_win(win)
{
}

WebServer::~WebServer()
{
    stop();
}

bool WebServer::isRunning() const
{
    return m_srv && m_srv->isListening();
}

QString WebServer::newSid() const
{
    QByteArray b(16, 0);
    for (int i = 0; i < b.size(); ++i)
        b[i] = char(QRandomGenerator::global()->bounded(256));
    return QString::fromLatin1(b.toHex());
}

QString WebServer::newRandomPassword() const
{
    QString s;
    for (int i = 0; i < 6; ++i)
        s += QChar('0' + QRandomGenerator::global()->bounded(10));
    return s;
}

void WebServer::setPassword(const QString &pwd)
{
    QByteArray salt(8, 0);
    for (int i = 0; i < salt.size(); ++i)
        salt[i] = char(QRandomGenerator::global()->bounded(256));
    m_salt = QString::fromLatin1(salt.toHex());
    m_hash = QString::fromLatin1(
        QCryptographicHash::hash((m_salt + QLatin1Char(':') + pwd).toUtf8(),
                                 QCryptographicHash::Sha256).toHex());
}

void WebServer::setPasswordHash(const QString &salt, const QString &hash)
{
    m_salt = salt;
    m_hash = hash;
}

bool WebServer::checkPwd(const QString &pwd) const
{
    if (m_hash.isEmpty())
        return false;
    const QString h = QString::fromLatin1(
        QCryptographicHash::hash((m_salt + QLatin1Char(':') + pwd).toUtf8(),
                                 QCryptographicHash::Sha256).toHex());
    return h == m_hash;
}

bool WebServer::start(const QString &bindAddr, quint16 port, QString *err)
{
    stop();

    m_srv = new QTcpServer(this);
    QHostAddress addr;
    if (bindAddr == QStringLiteral("0.0.0.0"))
        addr = QHostAddress::AnyIPv4;
    else
        addr = QHostAddress(bindAddr.isEmpty() ? QStringLiteral("127.0.0.1") : bindAddr);

    if (!m_srv->listen(addr, port))
    {
        if (err)
            *err = m_srv->errorString();
        delete m_srv;
        m_srv = 0;
        return false;
    }

    m_bind = bindAddr;
    m_port = port;
    connect(m_srv, &QTcpServer::newConnection, this, &WebServer::onNewConnection);
    emit logLine(QStringLiteral("网页服务已启动：http://%1:%2/")
                     .arg(addr == QHostAddress::AnyIPv4 ? QStringLiteral("本机 IP") : bindAddr)
                     .arg(port));
    return true;
}

void WebServer::stop()
{
    if (m_srv)
    {
        m_srv->close();
        m_srv->deleteLater();
        m_srv = 0;
    }
}

QString WebServer::clientIp(QTcpSocket *s) const
{
    return s ? s->peerAddress().toString() : QStringLiteral("?");
}

void WebServer::onNewConnection()
{
    if (!m_srv)
        return;
    while (QTcpSocket *s = m_srv->nextPendingConnection())
    {
        s->setProperty("buf", QByteArray());
        s->setProperty("handled", false);
        connect(s, &QTcpSocket::readyRead, this, [this, s]() { onSocketRead(s); });
        connect(s, &QTcpSocket::disconnected, s, &QObject::deleteLater);
        // 手机网络差，10 秒还不完整就丢掉，避免堆积
        QTimer::singleShot(10000, s, [s]() {
            if (s->state() != QAbstractSocket::UnconnectedState)
                s->abort();
        });
    }
}

void WebServer::onSocketRead(QTcpSocket *s)
{
    if (s->property("handled").toBool())
        return;

    QByteArray buf = s->property("buf").toByteArray() + s->readAll();
    s->setProperty("buf", buf);

    const int hdrEnd = buf.indexOf("\r\n\r\n");
    if (hdrEnd < 0)
    {
        if (buf.size() > 65536)
            s->abort();
        return;
    }

    const QByteArray head = buf.left(hdrEnd);
    const QList<QByteArray> lines = head.split('\n');
    if (lines.isEmpty())
    {
        s->abort();
        return;
    }

    QHash<QByteArray, QByteArray> headers;
    for (int i = 1; i < lines.size(); ++i)
    {
        const QByteArray ln = lines.at(i).trimmed();
        const int c = ln.indexOf(':');
        if (c > 0)
            headers.insert(ln.left(c).trimmed().toLower(), ln.mid(c + 1).trimmed());
    }

    const int need = headers.value("content-length").toInt();
    const QByteArray bodyAll = buf.mid(hdrEnd + 4);
    if (bodyAll.size() < need)
        return;     // body 还没收全

    const QList<QByteArray> first = lines.first().split(' ');
    const QByteArray method = first.value(0);
    QString path = QString::fromUtf8(first.value(1));
    if (path.isEmpty())
    {
        s->abort();
        return;
    }
    const int qm = path.indexOf(QLatin1Char('?'));
    if (qm >= 0)
        path = path.left(qm);

    s->setProperty("handled", true);
    handle(s, method, path, headers, bodyAll.left(need));
}

void WebServer::sendText(QTcpSocket *s, int code, const char *ctype, const QByteArray &body,
                         const QList<QByteArray> &extra)
{
    QByteArray out;
    const char *reason = code == 200 ? "OK" : (code == 401 ? "Unauthorized"
                                       : code == 403 ? "Forbidden"
                                       : code == 404 ? "Not Found"
                                       : code == 405 ? "Method Not Allowed"
                                       : code == 429 ? "Too Many Requests"
                                                     : "Error");
    out += "HTTP/1.1 " + QByteArray::number(code) + " " + reason + "\r\n";
    out += QByteArray("Content-Type: ") + ctype + "; charset=utf-8\r\n";
    out += "Content-Length: " + QByteArray::number(body.size()) + "\r\n";
    out += "Cache-Control: no-store\r\n";
    out += "Connection: close\r\n";
    for (int i = 0; i < extra.size(); ++i)
        out += extra.at(i) + "\r\n";
    out += "\r\n";
    out += body;

    s->write(out);
    s->flush();
    s->disconnectFromHost();
}

void WebServer::sendJson(QTcpSocket *s, int code, const QByteArray &json,
                         const QList<QByteArray> &extra)
{
    sendText(s, code, "application/json", json, extra);
}

void WebServer::sendJson(QTcpSocket *s, int code, const QJsonObject &obj,
                         const QList<QByteArray> &extra)
{
    sendJson(s, code, QJsonDocument(obj).toJson(QJsonDocument::Compact), extra);
}

QString WebServer::cookieSid(const QHash<QByteArray, QByteArray> &headers) const
{
    const QByteArray ck = headers.value("cookie");
    if (ck.isEmpty())
        return QString();
    const QList<QByteArray> parts = ck.split(';');
    for (int i = 0; i < parts.size(); ++i)
    {
        const QByteArray p = parts.at(i).trimmed();
        if (p.startsWith("cga_sid="))
            return QString::fromLatin1(p.mid(8));
    }
    return QString();
}

bool WebServer::checkSession(const QHash<QByteArray, QByteArray> &headers, bool needUnlock,
                            QString *why, QString *sidOut) const
{
    const QString sid = cookieSid(headers);
    if (sidOut)
        *sidOut = sid;
    if (sid.isEmpty() || !m_sessions.contains(sid))
    {
        if (why)
            *why = QStringLiteral("未登录");
        return false;
    }
    const Session &se = m_sessions[sid];
    const qint64 now = QDateTime::currentMSecsSinceEpoch();
    if (se.expire < now)
    {
        if (why)
            *why = QStringLiteral("登录已过期");
        return false;
    }
    if (needUnlock && se.unlockUntil < now)
    {
        if (why)
            *why = QStringLiteral("需要先「允许操作」解锁");
        return false;
    }
    return true;
}

void WebServer::audit(const QString &ip, const QString &what, const QString &detail, bool ok)
{
    const QString path = QCoreApplication::applicationDirPath() + QStringLiteral("/manager-audit.log");
    QFile f(path);
    if (!f.open(QIODevice::WriteOnly | QIODevice::Append))
        return;
    QTextStream ts(&f);
    ts.setCodec("UTF-8");
    ts << QDateTime::currentDateTime().toString(QStringLiteral("yyyy-MM-dd HH:mm:ss"))
       << " | " << ip << " | " << what << " | " << detail
       << " | " << (ok ? "OK" : "FAIL") << "\n";
}

void WebServer::handle(QTcpSocket *s, const QByteArray &method, const QString &path,
                       const QHash<QByteArray, QByteArray> &headers, const QByteArray &body)
{
    const QString ip = clientIp(s);
    const bool isPost = (method == "POST");
    const bool isGet = (method == "GET");

    // 防跨站提交：所有 POST 都必须带这个自定义头，跨站表单带不了；
    // 跨域 fetch 带它要预检，而本服务不应答 OPTIONS/CORS
    if (isPost && headers.value("x-requested-with").toLower() != "manage")
    {
        QJsonObject o;
        o.insert("ok", false);
        o.insert("msg", QStringLiteral("缺少 X-Requested-With，拒绝跨站提交"));
        sendJson(s, 403, o);
        return;
    }

    // ---------------- 页面 ----------------
    if (isGet && (path == QLatin1String("/") || path == QLatin1String("/index.html")))
    {
        sendText(s, 200, "text/html", QByteArray(kPage));
        return;
    }

    // ---------------- 登录 ----------------
    if (path == QLatin1String("/api/login") && isPost)
    {
        const qint64 now = QDateTime::currentMSecsSinceEpoch();
        if (m_lockUntil.value(ip) > now)
        {
            QJsonObject o;
            o.insert("ok", false);
            o.insert("msg", QStringLiteral("试错太多次，等 5 分钟再试"));
            sendJson(s, 429, o);
            return;
        }

        const QJsonObject req = QJsonDocument::fromJson(body).object();
        const QString pwd = req.value(QStringLiteral("pwd")).toString();
        if (!checkPwd(pwd))
        {
            const int n = m_failCount.value(ip) + 1;
            m_failCount.insert(ip, n);
            if (n >= 5)
            {
                m_lockUntil.insert(ip, now + 5 * 60 * 1000);
                m_failCount.insert(ip, 0);
            }
            audit(ip, QStringLiteral("login"), QStringLiteral("口令错误 %1 次").arg(n), false);
            QJsonObject o;
            o.insert("ok", false);
            o.insert("msg", QStringLiteral("口令不对（%1 次，5 次锁 5 分钟）").arg(n));
            sendJson(s, 200, o);
            return;
        }

        m_failCount.remove(ip);
        const QString sid = newSid();
        Session se;
        se.expire = now + 7LL * 24 * 3600 * 1000;
        se.unlockUntil = 0;
        se.ip = ip;
        m_sessions.insert(sid, se);

        audit(ip, QStringLiteral("login"), QStringLiteral("登录成功"), true);
        QJsonObject o;
        o.insert("ok", true);
        sendJson(s, 200, o, QList<QByteArray>()
                 << QByteArray("Set-Cookie: cga_sid=" + sid.toLatin1()
                               + "; Path=/; Max-Age=604800; HttpOnly; SameSite=Strict"));
        return;
    }

    if (path == QLatin1String("/api/logout") && isPost)
    {
        QString sid;
        checkSession(headers, false, 0, &sid);
        if (!sid.isEmpty())
            m_sessions.remove(sid);
        QJsonObject o;
        o.insert("ok", true);
        sendJson(s, 200, o, QList<QByteArray>() << QByteArray("Set-Cookie: cga_sid=; Path=/; Max-Age=0"));
        return;
    }

    // 下面都要登录
    QString why;
    QString sid;
    const bool needUnlock = isPost && path != QLatin1String("/api/unlock");
    if (!checkSession(headers, false, &why, &sid))
    {
        QJsonObject o;
        o.insert("ok", false);
        o.insert("msg", why);
        sendJson(s, 401, o);
        return;
    }

    // ---------------- 解锁写权限 ----------------
    if (path == QLatin1String("/api/unlock") && isPost)
    {
        const qint64 now = QDateTime::currentMSecsSinceEpoch();
        if (m_lockUntil.value(ip) > now)
        {
            QJsonObject o;
            o.insert("ok", false);
            o.insert("msg", QStringLiteral("试错太多次，等 5 分钟"));
            sendJson(s, 429, o);
            return;
        }
        const QJsonObject req = QJsonDocument::fromJson(body).object();
        if (!checkPwd(req.value(QStringLiteral("pwd")).toString()))
        {
            const int n = m_failCount.value(ip) + 1;
            m_failCount.insert(ip, n);
            if (n >= 5)
            {
                m_lockUntil.insert(ip, now + 5 * 60 * 1000);
                m_failCount.insert(ip, 0);
            }
            QJsonObject o;
            o.insert("ok", false);
            o.insert("msg", QStringLiteral("口令不对"));
            sendJson(s, 200, o);
            return;
        }
        m_sessions[sid].unlockUntil = now + 10 * 60 * 1000;
        audit(ip, QStringLiteral("unlock"), QStringLiteral("解锁 10 分钟"), true);
        QJsonObject o;
        o.insert("ok", true);
        o.insert("minutes", 10);
        sendJson(s, 200, o);
        return;
    }

    // ---------------- 状态 ----------------
    if (path == QLatin1String("/api/state") && isGet)
    {
        QJsonObject o = m_win ? m_win->webState() : QJsonObject();
        o.insert("ok", true);
        o.insert("unlocked", m_sessions.value(sid).unlockUntil > QDateTime::currentMSecsSinceEpoch());
        sendJson(s, 200, o);
        return;
    }

    if (path == QLatin1String("/api/scripts") && isGet)
    {
        QJsonObject o;
        o.insert("ok", true);
        o.insert("scripts", m_win ? m_win->webScripts() : QJsonArray());
        sendJson(s, 200, o);
        return;
    }

    if (!isPost)
    {
        sendJson(s, 405, QJsonObject());
        return;
    }

    // ---------------- 写操作：必须解锁 ----------------
    if (!checkSession(headers, true, &why, &sid))
    {
        QJsonObject o;
        o.insert("ok", false);
        o.insert("msg", why);
        sendJson(s, 403, o);
        return;
    }

    const QJsonObject req = QJsonDocument::fromJson(body).object();

    if (path == QLatin1String("/api/qopts"))
    {
        const QJsonObject r = m_win ? m_win->webQueueOptions(req) : QJsonObject();
        audit(ip, QStringLiteral("qopts"),
              QString::fromUtf8(QJsonDocument(req).toJson(QJsonDocument::Compact)),
              r.value(QStringLiteral("ok")).toBool());
        sendJson(s, 200, r);
        return;
    }

    if (path == QLatin1String("/api/qrun"))
    {
        const QJsonObject r = m_win ? m_win->webQueueRun(req) : QJsonObject();
        audit(ip, QStringLiteral("qrun"),
              QString::fromUtf8(QJsonDocument(req).toJson(QJsonDocument::Compact)),
              r.value(QStringLiteral("ok")).toBool());
        sendJson(s, 200, r);
        return;
    }

    if (path == QLatin1String("/api/cmd"))
    {
        const QJsonObject r = m_win ? m_win->webCommand(req) : QJsonObject();
        audit(ip, QStringLiteral("cmd"),
              req.value(QStringLiteral("action")).toString()
                  + QLatin1Char(' ') + QString::fromUtf8(QJsonDocument(req).toJson(QJsonDocument::Compact)),
              r.value(QStringLiteral("ok")).toBool());
        sendJson(s, 200, r);
        return;
    }

    if (path == QLatin1String("/api/queue"))
    {
        const QJsonObject r = m_win ? m_win->webQueue(req) : QJsonObject();
        audit(ip, QStringLiteral("queue"),
              QString::fromUtf8(QJsonDocument(req).toJson(QJsonDocument::Compact)),
              r.value(QStringLiteral("ok")).toBool());
        sendJson(s, 200, r);
        return;
    }

    if (path == QLatin1String("/api/rules"))
    {
        const QJsonObject r = m_win ? m_win->webRules(req) : QJsonObject();
        audit(ip, QStringLiteral("rules"),
              QString::fromUtf8(QJsonDocument(req).toJson(QJsonDocument::Compact)),
              r.value(QStringLiteral("ok")).toBool());
        sendJson(s, 200, r);
        return;
    }

    sendJson(s, 404, QJsonObject());
}

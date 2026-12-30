// Desk Buddy - Grain Store Monitor
// ESP8266 + DHT22 (D5) + 16x2 I2C LCD (SDA D2, SCL D1)
// WiFi: componentbazaar.in | Pass: 12345678 | http://192.168.4.1
// Libs: WebSockets (Markus Sattler), LiquidCrystal_I2C, DHT sensor

#include <ESP8266WiFi.h>
#include <ESP8266WebServer.h>
#include <WebSocketsServer.h>
#include <Wire.h>
#include <LiquidCrystal_I2C.h>
#include <DHT.h>
#include <math.h>

const char* AP_NAME = "componentbazaar.in";
const char* AP_PASS = "12345678";

LiquidCrystal_I2C lcd(0x27, 16, 2);
DHT dht(D5, DHT22);
ESP8266WebServer server(80);
WebSocketsServer ws(81);

const unsigned long READ_INTERVAL_MS = 2000UL;
const unsigned long LED_BLINK_MS = 300UL;
const int LED_PIN = D8;
const int MAX_POINTS = 150; // 150 x 2s = last 5 minutes

float humidity = NAN, temperature = NAN;
float hMin = NAN, hMax = NAN, tMin = NAN, tMax = NAN;

int16_t hHist[MAX_POINTS], tHist[MAX_POINTS];
int head = 0, total = 0;
unsigned long lastRead = 0, lastLcdFlip = 0, lastLedToggle = 0;
bool showIpLine = true, ledState = false;

void updateLed(unsigned long now) {
  bool alert = (!isnan(humidity) && humidity >= 70.0f) ||
               (!isnan(temperature) && temperature >= 70.0f);
  if (alert) {
    if (now - lastLedToggle >= LED_BLINK_MS) {
      lastLedToggle = now;
      ledState = !ledState;
      digitalWrite(LED_PIN, ledState ? HIGH : LOW);
    }
  } else if (ledState) {
    ledState = false;
    digitalWrite(LED_PIN, LOW);
  }
}

float calcDewPoint(float t, float h) {
  if (isnan(t) || isnan(h) || h <= 0.0f) return NAN;
  const float a = 17.625f, b = 243.04f;
  float alpha = logf(h / 100.0f) + (a * t) / (b + t);
  return (b * alpha) / (a - alpha);
}

void fmtNum(char* out, size_t n, float v) {
  if (isnan(v) || isinf(v)) snprintf(out, n, "null");
  else snprintf(out, n, "%.1f", v);
}

const char PAGE[] PROGMEM = R"=====(<!DOCTYPE html>
<html lang="en">
<head>
<meta charset="utf-8">
<meta name="viewport" content="width=device-width,initial-scale=1">
<title>Grain Store Monitor</title>
<style>
:root{
  --bg:#f4f4f2;--card:#fff;--fg:#111;--mut:#666;
  --line:#e2e2de;--soft:#f8f8f6;--fill:rgba(17,17,17,0.07);
}
html.dark{
  --bg:#0b0b0b;--card:#141414;--fg:#f2f2f2;--mut:#9a9a9a;
  --line:#2b2b2b;--soft:#1c1c1c;--fill:rgba(242,242,242,0.1);
}
*{box-sizing:border-box;margin:0;padding:0}
body{
  background:var(--bg);color:var(--fg);
  font:14px/1.5 -apple-system,"Segoe UI",Roboto,sans-serif;
}
.mono,.num,td.n{
  font-family:ui-monospace,Menlo,Consolas,monospace;
}
.bar{
  position:sticky;top:0;z-index:5;background:var(--card);
  border-bottom:1px solid var(--line);padding:10px 14px;
}
.bar-in{
  max-width:760px;margin:0 auto;display:flex;
  justify-content:space-between;align-items:center;gap:8px;
  flex-wrap:wrap;
}
.brand{display:flex;align-items:center;gap:10px}
.brand b{font-size:15px}
.dot{font-size:12px;color:var(--mut)}
.dot.ok{color:var(--fg);font-weight:600}
.acts{display:flex;gap:6px;align-items:center}
button{
  background:var(--card);color:var(--fg);
  border:1px solid var(--line);border-radius:6px;
  padding:5px 10px;font:inherit;font-size:12px;cursor:pointer;
}
button:hover{border-color:var(--fg)}
button.on{background:var(--fg);color:var(--card);border-color:var(--fg)}
main{max-width:760px;margin:0 auto;padding:16px 14px 36px}
section{
  background:var(--card);border:1px solid var(--line);
  border-radius:10px;margin-bottom:14px;overflow:hidden;
}
.hd{
  padding:11px 14px;border-bottom:1px solid var(--line);
  display:flex;justify-content:space-between;align-items:center;
  gap:8px;flex-wrap:wrap;
}
.hd h2{font-size:13px;font-weight:600;letter-spacing:0.3px}
.hd span{font-size:12px;color:var(--mut)}
.now{display:grid;grid-template-columns:1fr 1fr}
.now>div{padding:16px 14px}
.now>div+div{border-left:1px solid var(--line)}
.lbl{font-size:12px;color:var(--mut)}
.num{
  font-size:38px;font-weight:700;letter-spacing:-1.5px;
  line-height:1.15;margin-top:2px;white-space:nowrap;
}
.num small{font-size:14px;color:var(--mut);font-weight:500;letter-spacing:0}
.trnd{font-size:18px;margin-left:4px;color:var(--mut)}
.sub{font-size:11.5px;color:var(--mut);margin-top:6px}
.stats{
  display:grid;grid-template-columns:repeat(3,1fr);
  border-top:1px solid var(--line);background:var(--soft);
}
.stats>div{padding:10px 14px}
.stats>div+div{border-left:1px solid var(--line)}
.stats b{display:block;font-size:14px;margin-top:1px}
.verdict{
  border-top:1px solid var(--line);padding:10px 14px;
  font-size:13px;font-weight:500;
}
.verdict.bad{background:var(--fg);color:var(--card);font-weight:600}
.gwrap{position:relative;padding:6px 0 2px}
canvas{
  width:100%;height:210px;display:block;
  touch-action:pan-y;cursor:crosshair;
}
.tip{
  position:absolute;top:10px;right:14px;font-size:11.5px;
  background:var(--card);border:1px solid var(--fg);
  padding:2px 7px;border-radius:5px;pointer-events:none;display:none;
}
.note{font-size:12px;color:var(--mut);padding:8px 14px 12px}
.ctrl{
  padding:12px 14px;display:flex;gap:8px;
  flex-wrap:wrap;align-items:center;border-bottom:1px solid var(--line);
}
.tabs{display:flex;gap:4px}
.ctrl input{
  flex:1;min-width:150px;padding:6px 10px;
  border:1px solid var(--line);border-radius:6px;
  background:var(--card);color:var(--fg);font:inherit;font-size:13px;
}
.ctrl input:focus{outline:none;border-color:var(--fg)}
.filters{
  padding:8px 14px;display:flex;gap:6px;flex-wrap:wrap;
  align-items:center;border-bottom:1px solid var(--line);
  background:var(--soft);
}
.pill{padding:3px 9px;border-radius:99px;font-size:11.5px}
.sum{margin-left:auto;font-size:11.5px;color:var(--mut)}
.tw{overflow-x:auto}
table{width:100%;border-collapse:collapse;font-size:13px}
th,td{
  text-align:left;padding:9px 10px;
  border-bottom:1px solid var(--line);white-space:nowrap;
}
th{font-size:11.5px;color:var(--mut);font-weight:600}
tr:last-child td{border-bottom:0}
.tag{
  display:inline-block;padding:2px 7px;border-radius:99px;
  font-size:11px;border:1px solid var(--line);
}
.tag.w{border:1px dashed var(--fg);font-weight:600}
.tag.d{
  background:var(--fg);color:var(--card);
  border-color:var(--fg);font-weight:600;
}
.foot{
  text-align:center;font-size:11.5px;color:var(--mut);
  padding:6px 0 0;
}
@media(max-width:460px){
  .num{font-size:32px}
  .stats>div{padding:9px 10px}
}
</style>
</head>
<body>
<div class="bar">
  <div class="bar-in">
    <div class="brand">
      <b>componentbazaar.in</b>
      <span class="dot" id="link">Connecting...</span>
    </div>
    <div class="acts">
      <button id="alarmBtn">Alarm: Off</button>
      <button id="csvBtn">CSV</button>
      <button id="themeBtn">Dark</button>
    </div>
  </div>
</div>

<main>
  <section>
    <div class="hd">
      <h2>Live Reading</h2>
      <span>
        <span id="ago">--</span> · <span id="up">--</span>
        <button id="rstBtn" style="margin-left:6px;padding:2px 7px">
          Reset Min/Max
        </button>
      </span>
    </div>
    <div class="now">
      <div>
        <div class="lbl">Humidity</div>
        <div class="num">
          <span id="h">--</span><small> %</small>
          <span id="htr" class="trnd">→</span>
        </div>
        <div class="sub mono">
          Min <span id="hmin">--</span> · Avg <span id="havg">--</span>
          · Max <span id="hmax">--</span>
        </div>
      </div>
      <div>
        <div class="lbl">Temperature</div>
        <div class="num">
          <span id="t">--</span><small> °C</small>
          <span id="ttr" class="trnd">→</span>
        </div>
        <div class="sub mono">
          Min <span id="tmin">--</span> · Avg <span id="tavg">--</span>
          · Max <span id="tmax">--</span>
        </div>
      </div>
    </div>
    <div class="stats">
      <div>
        <div class="lbl">Dew Point</div>
        <b class="mono" id="dp">-- °C</b>
      </div>
      <div>
        <div class="lbl">Condensation Gap</div>
        <b class="mono" id="sp">-- °C</b>
      </div>
      <div>
        <div class="lbl">Air Water</div>
        <b class="mono" id="ah">-- g/m³</b>
      </div>
    </div>
    <div class="verdict" id="verdict">Waiting for sensor data...</div>
  </section>

  <section>
    <div class="hd">
      <h2>Humidity History</h2>
      <span id="hmeta">0 pts</span>
    </div>
    <div class="gwrap">
      <canvas id="gh"></canvas>
      <div class="tip mono" id="tiph"></div>
    </div>
    <p class="note">
      Dashed lines: 60% oilseeds, 65% grains, 70% danger.
    </p>
  </section>

  <section>
    <div class="hd">
      <h2>Temperature History</h2>
      <span id="tmeta">0 pts</span>
    </div>
    <div class="gwrap">
      <canvas id="gt"></canvas>
      <div class="tip mono" id="tipt"></div>
    </div>
    <p class="note">
      Dashed lines: 15°C ideal, 25°C safe limit, 30°C danger.
    </p>
  </section>

  <section>
    <div class="ctrl">
      <div class="tabs">
        <button class="on" id="tabH">Humidity Guide</button>
        <button id="tabT">Temperature Guide</button>
      </div>
      <input id="q" type="search" placeholder="Search crop...">
    </div>
    <div class="filters">
      <button class="pill on" data-f="all">All</button>
      <button class="pill" data-f="0">Safe</button>
      <button class="pill" data-f="1">Caution</button>
      <button class="pill" data-f="2">Danger</button>
      <span class="sum mono" id="sum">--</span>
    </div>
    <div class="tw">
      <table>
        <thead id="thead"></thead>
        <tbody id="rows"></tbody>
      </table>
    </div>
    <p class="note" id="tnote"></p>
  </section>

  <div class="foot mono">
    <span id="ip">192.168.4.1</span> · <span id="clock">--</span>
  </div>
</main>

<script>
// [name, safeRH, dangerRH, grainMoisture%, safeTempC, dangerTempC]
var crops=[
["Wheat",65,70,"13%",25,30],
["Paddy",65,70,"14%",25,30],
["Rice",65,70,"13%",25,30],
["Maize",65,70,"13%",23,27],
["Sorghum",65,70,"12.5%",25,30],
["Pearl millet",65,70,"12%",22,28],
["Barley",65,70,"12%",22,28],
["Finger millet",65,70,"12%",25,30],
["Chickpea",65,70,"10-12%",25,30],
["Pigeon pea",65,70,"10-12%",25,30],
["Green gram",65,70,"10-12%",25,30],
["Black gram",65,70,"10-12%",25,30],
["Lentil",65,70,"10-12%",25,30],
["Kidney bean",65,70,"12-15%",25,30],
["Soybean",60,65,"11%",20,25],
["Groundnut",60,65,"7%",20,25],
["Mustard",60,65,"8%",20,25],
["Sesame",60,65,"7-8%",20,25],
["Sunflower",60,65,"9%",20,25]
];

function $(id){return document.getElementById(id)}

var CLR={fg:"#111",mut:"#666",line:"#e2e2de",fill:"rgba(17,17,17,0.07)"};
function readColors(){
  var s=getComputedStyle(document.documentElement);
  CLR.fg=s.getPropertyValue("--fg").trim();
  CLR.mut=s.getPropertyValue("--mut").trim();
  CLR.line=s.getPropertyValue("--line").trim();
  CLR.fill=s.getPropertyValue("--fill").trim();
}

var MAX=150,IV=2000,STORE="gsm_v1";
var hh=[],th=[],ts=[];
var curH=null,curT=null;
var mode="h",filterQ="",filterS="all";
var lastMsg=0,sock=null,alarmOn=false,audioCtx=null,lastBeep=0;
var hover={gh:null,gt:null};

function saveLocal(){
  try{
    localStorage.setItem(STORE,JSON.stringify({hh:hh,th:th,ts:ts,iv:IV}));
  }catch(e){}
}
function loadLocal(){
  try{
    var r=localStorage.getItem(STORE);
    if(!r)return;
    var o=JSON.parse(r);
    if(Array.isArray(o.hh)&&Array.isArray(o.th)&&o.hh.length){
      hh=o.hh.slice(-MAX);
      th=o.th.slice(-MAX);
      ts=Array.isArray(o.ts)?o.ts.slice(-MAX):[];
      if(o.iv)IV=o.iv;
      if(ts.length!==hh.length){
        var now=Date.now();ts=[];
        for(var i=0;i<hh.length;i++)ts.push(now-(hh.length-1-i)*IV);
      }
      curH=hh[hh.length-1];
      curT=th[th.length-1];
    }
  }catch(e){}
}

function dewPoint(t,h){
  if(t===null||h===null||h<=0)return null;
  var a=17.625,b=243.04,al=Math.log(h/100)+(a*t)/(b+t);
  return (b*al)/(a-al);
}
function absHum(t,h){
  if(t===null||h===null)return null;
  var es=6.112*Math.exp((17.67*t)/(t+243.5));
  return (es*h*2.1674)/(273.15+t);
}
function arrAvg(a){
  var s=0,c=0;
  for(var i=0;i<a.length;i++)if(a[i]!==null){s+=a[i];c++}
  return c?s/c:null;
}
function trend(a,eps){
  var n=a.length,now=null,old=null,off=Math.min(15,n-1);
  if(n<4)return "→";
  for(var i=n-1;i>=0;i--)if(a[i]!==null){now=a[i];break}
  for(var j=n-1-off;j>=0;j--)if(a[j]!==null){old=a[j];break}
  if(now===null||old===null)return "→";
  var d=now-old;
  return d>=eps?"↑":d<=-eps?"↓":"→";
}
function fmtSpan(sec){
  sec=Math.max(0,Math.round(sec));
  if(sec<60)return sec+"s";
  var m=Math.floor(sec/60),s=sec%60;
  return s?m+"m "+s+"s":m+"m";
}

function stH(h,c){
  if(h===null)return [-1,"--",""];
  if(h<=c[1])return [0,"Safe",""];
  if(h<=c[2])return [1,"Caution","w"];
  return [2,"Danger","d"];
}
function stT(t,c){
  if(t===null)return [-1,"--",""];
  if(t<=c[4])return [0,"Safe",""];
  if(t<=c[5])return [1,"Caution","w"];
  return [2,"Danger","d"];
}
function renderTable(){
  var isH=mode==="h";
  $("tabH").className=isH?"on":"";
  $("tabT").className=isH?"":"on";
  $("thead").innerHTML=isH
    ?"<tr><th>Crop</th><th>Safe</th><th>Danger</th>"+
     "<th>Grain</th><th>Status</th></tr>"
    :"<tr><th>Crop</th><th>Ideal</th><th>Safe</th>"+
     "<th>Danger</th><th>Status</th></tr>";
  $("tnote").textContent=isH
    ?"Air humidity limits. Grain = max moisture inside grain."
    :"FAO/TNAU guide. Maize/groundnut risk aflatoxin above 25-27°C.";

  var q=filterQ.trim().toLowerCase(),out="",c0=0,c1=0,c2=0;
  for(var i=0;i<crops.length;i++){
    var c=crops[i],s=isH?stH(curH,c):stT(curT,c);
    if(s[0]===0)c0++;else if(s[0]===1)c1++;else if(s[0]===2)c2++;
    if(q&&c[0].toLowerCase().indexOf(q)<0)continue;
    if(filterS!=="all"&&String(s[0])!==filterS)continue;
    if(isH){
      out+="<tr><td><b>"+c[0]+"</b></td><td class=n>≤"+c[1]+"%</td>"+
        "<td class=n>&gt;"+c[2]+"%</td><td class=n>"+c[3]+"</td>"+
        "<td><span class='tag "+s[2]+"'>"+s[1]+"</span></td></tr>";
    }else{
      out+="<tr><td><b>"+c[0]+"</b></td><td class=n>≤15°C</td>"+
        "<td class=n>≤"+c[4]+"°C</td><td class=n>&gt;"+c[5]+"°C</td>"+
        "<td><span class='tag "+s[2]+"'>"+s[1]+"</span></td></tr>";
    }
  }
  $("rows").innerHTML=out||
    "<tr><td colspan='5' style='color:var(--mut)'>No match</td></tr>";
  $("sum").textContent=(c0+c1+c2)
    ?c0+" Safe · "+c1+" Caution · "+c2+" Danger":"--";
}

function niceStep(range,target){
  var raw=range/target;
  var pow=Math.pow(10,Math.floor(Math.log10(raw||1)));
  var n=raw/pow;
  return Math.max(0.5,(n<=1?1:n<=2?2:n<=5?5:10)*pow);
}
function smooth(x,p){
  var n=p.length,d=[],m=[],i;
  if(!n)return;
  x.moveTo(p[0][0],p[0][1]);
  if(n===1)return;
  if(n===2){x.lineTo(p[1][0],p[1][1]);return}
  for(i=0;i<n-1;i++){
    var dx=p[i+1][0]-p[i][0];
    d[i]=dx>1e-6?(p[i+1][1]-p[i][1])/dx:0;
  }
  m[0]=d[0];m[n-1]=d[n-2];
  for(i=1;i<n-1;i++)m[i]=d[i-1]*d[i]<=0?0:(d[i-1]+d[i])*0.5;
  for(i=0;i<n-1;i++){
    if(Math.abs(d[i])<1e-6){m[i]=0;m[i+1]=0;continue}
    var a=m[i]/d[i],b=m[i+1]/d[i],s=a*a+b*b;
    if(s>9){var k=3/Math.sqrt(s);m[i]=k*a*d[i];m[i+1]=k*b*d[i]}
  }
  for(i=0;i<n-1;i++){
    var h=(p[i+1][0]-p[i][0])/3;
    x.bezierCurveTo(
      p[i][0]+h,p[i][1]+m[i]*h,
      p[i+1][0]-h,p[i+1][1]-m[i+1]*h,
      p[i+1][0],p[i+1][1]
    );
  }
}
function ensureSize(c){
  var r=window.devicePixelRatio||1,W=c.clientWidth,H=c.clientHeight;
  if(c._w!==W||c._h!==H||c._r!==r){
    c._w=W;c._h=H;c._r=r;
    c.width=Math.max(1,Math.round(W*r));
    c.height=Math.max(1,Math.round(H*r));
  }
  return {W:W,H:H,r:r};
}
function drawGraph(id,data,unit,marks){
  var c=$(id),sz=ensureSize(c),W=sz.W,H=sz.H,x=c.getContext("2d");
  x.setTransform(sz.r,0,0,sz.r,0,0);
  x.clearRect(0,0,W,H);

  var v=[];
  for(var k=0;k<data.length;k++)if(data[k]!==null)v.push(data[k]);
  var meta=$(id==="gh"?"hmeta":"tmeta");
  var spanS=data.length>1?(data.length-1)*(IV/1000):0;
  meta.textContent=v.length+" pts"+(spanS?" · "+fmtSpan(spanS):"");

  x.font="11px ui-monospace,Menlo,Consolas,monospace";
  if(!v.length){
    x.fillStyle=CLR.mut;
    x.fillText("Waiting for data...",14,26);
    return;
  }

  var mn=Math.min.apply(null,v),mx=Math.max.apply(null,v);
  var pad=Math.max(0.8,(mx-mn)*0.15);
  var lo=mn-pad,hi=mx+pad;
  if(hi-lo<2){var mid=(lo+hi)*0.5;lo=mid-1;hi=mid+1}
  var step=niceStep(hi-lo,4);
  lo=Math.floor(lo/step)*step;hi=Math.ceil(hi/step)*step;

  var L=44,R=14,T=14,B=22,PW=W-L-R,PH=H-T-B;
  var n=data.length;
  function Y(a){return T+(hi-a)/(hi-lo)*PH}
  // Auto-fit X axis so even 2 readings fill the chart smoothly
  function X(i){return n<=1?L+PW:L+(i/(n-1))*PW}

  x.strokeStyle=CLR.line;x.lineWidth=1;x.fillStyle=CLR.mut;
  for(var a=lo;a<=hi+1e-6;a+=step){
    var gy=Y(a);
    x.beginPath();x.moveTo(L,gy);x.lineTo(W-R,gy);x.stroke();
    x.fillText((step<1?a.toFixed(1):a.toFixed(0)),8,gy+4);
  }
  x.fillText(spanS?"-"+fmtSpan(spanS):"start",L,H-6);
  if(spanS>8)x.fillText("-"+fmtSpan(spanS/2),L+PW/2-12,H-6);
  x.fillText("now",W-R-22,H-6);

  (marks||[]).forEach(function(mk){
    if(mk<lo||mk>hi)return;
    var my=Y(mk);
    x.setLineDash([5,4]);x.strokeStyle=CLR.mut;
    x.beginPath();x.moveTo(L,my);x.lineTo(W-R,my);x.stroke();
    x.setLineDash([]);
    x.fillStyle=CLR.mut;
    x.fillText(mk+(unit==="%RH"?"%":"°"),W-R-28,my-3);
  });

  x.strokeStyle=CLR.fg;x.lineWidth=2.2;
  x.lineJoin="round";x.lineCap="round";
  var seg=[];
  for(var i=0;i<=n;i++){
    var val=i<n?data[i]:null;
    if(val!==null){seg.push([X(i),Y(val)]);continue}
    if(seg.length){
      if(seg.length>1){
        x.beginPath();smooth(x,seg);
        x.lineTo(seg[seg.length-1][0],H-B);
        x.lineTo(seg[0][0],H-B);x.closePath();
        x.fillStyle=CLR.fill;x.fill();
      }
      x.beginPath();smooth(x,seg);x.stroke();
      var e=seg[seg.length-1];
      x.fillStyle=CLR.fg;
      x.beginPath();x.arc(e[0],e[1],3.2,0,Math.PI*2);x.fill();
      seg=[];
    }
  }

  var hx=hover[id],tip=$(id==="gh"?"tiph":"tipt");
  if(hx!==null&&hx>=L&&hx<=W-R&&n){
    var best=-1,bd=1e9;
    for(var j=0;j<n;j++){
      if(data[j]===null)continue;
      var d=Math.abs(X(j)-hx);
      if(d<bd){bd=d;best=j}
    }
    if(best>=0){
      var px=X(best),py=Y(data[best]);
      x.setLineDash([3,3]);x.strokeStyle=CLR.fg;x.lineWidth=1;
      x.beginPath();x.moveTo(px,T);x.lineTo(px,H-B);x.stroke();
      x.setLineDash([]);
      x.fillStyle=CLR.fg;
      x.beginPath();x.arc(px,py,4.5,0,Math.PI*2);x.fill();
      var ageS=(n-1-best)*(IV/1000);
      tip.style.display="block";
      tip.textContent=data[best].toFixed(1)+" "+unit+
        " · "+fmtSpan(ageS)+" ago";
      return;
    }
  }
  tip.style.display="none";
}

function drawAll(){
  drawGraph("gh",hh,"%RH",[60,65,70]);
  drawGraph("gt",th,"°C",[15,25,30]);
}
function bindInspect(id){
  var c=$(id);
  function mv(e){
    var rc=c.getBoundingClientRect();
    hover[id]=e.clientX-rc.left;
    drawAll();
  }
  c.addEventListener("pointermove",mv);
  c.addEventListener("pointerdown",mv);
  c.addEventListener("pointerleave",function(){hover[id]=null;drawAll()});
  c.addEventListener("pointercancel",function(){hover[id]=null;drawAll()});
}

function beep(){
  if(!alarmOn)return;
  var now=Date.now();if(now-lastBeep<15000)return;
  lastBeep=now;
  try{
    var AC=window.AudioContext||window.webkitAudioContext;
    if(!audioCtx)audioCtx=new AC();
    var o=audioCtx.createOscillator(),g=audioCtx.createGain();
    o.type="sine";o.frequency.value=880;g.gain.value=0.07;
    o.connect(g);g.connect(audioCtx.destination);
    o.start();o.stop(audioCtx.currentTime+0.16);
  }catch(e){}
}

function exportCSV(){
  if(!hh.length){alert("No data yet.");return}
  var lines=["Time,Humidity_%RH,Temp_C,DewPoint_C,Gap_C"];
  for(var i=0;i<hh.length;i++){
    var tStr=ts[i]?new Date(ts[i]).toISOString():"";
    var h=hh[i],t=th[i],dp=dewPoint(t,h);
    var sp=(t!==null&&dp!==null)?(t-dp):null;
    lines.push([
      tStr,
      h===null?"":h.toFixed(1),
      t===null?"":t.toFixed(1),
      dp===null?"":dp.toFixed(1),
      sp===null?"":sp.toFixed(1)
    ].join(","));
  }
  var blob=new Blob([lines.join("\n")],{type:"text/csv"});
  var a=document.createElement("a");
  a.href=URL.createObjectURL(blob);
  a.download="grain-store-log.csv";
  a.click();
  setTimeout(function(){URL.revokeObjectURL(a.href)},1000);
}

function showStats(d){
  if(d.up!==undefined){
    var u=d.up;
    $("up").textContent=Math.floor(u/3600)+"h "+
      Math.floor(u%3600/60)+"m "+(u%60)+"s";
  }
  $("h").textContent=curH===null?"--":curH.toFixed(1);
  $("t").textContent=curT===null?"--":curT.toFixed(1);
  $("htr").textContent=trend(hh,0.4);
  $("ttr").textContent=trend(th,0.2);

  var ha=arrAvg(hh),ta=arrAvg(th);
  $("hmin").textContent=d.hmin==null?"--":d.hmin.toFixed(1);
  $("hmax").textContent=d.hmax==null?"--":d.hmax.toFixed(1);
  $("havg").textContent=ha===null?"--":ha.toFixed(1);
  $("tmin").textContent=d.tmin==null?"--":d.tmin.toFixed(1);
  $("tmax").textContent=d.tmax==null?"--":d.tmax.toFixed(1);
  $("tavg").textContent=ta===null?"--":ta.toFixed(1);

  var dp=dewPoint(curT,curH),ah=absHum(curT,curH);
  var sp=(curT!==null&&dp!==null)?curT-dp:null;
  $("dp").textContent=dp===null?"-- °C":dp.toFixed(1)+" °C";
  $("sp").textContent=sp===null?"-- °C":sp.toFixed(1)+" °C";
  $("ah").textContent=ah===null?"-- g/m³":ah.toFixed(1)+" g/m³";

  var v=$("verdict");v.className="";
  var bad=false,msg="";
  if(curH===null||curT===null){
    msg="Sensor error. Check DHT22 wiring on D5.";
  }else if(curH>70){
    bad=true;msg="Danger: High humidity (>70%). Risk of mold.";
  }else if(curT>30){
    bad=true;msg="Danger: High temperature (>30°C). Ventilate store.";
  }else if(sp!==null&&sp<=3){
    bad=true;msg="Danger: Condensation risk (gap ≤ 3°C).";
  }else if(curH>65||curT>25){
    msg="Caution: Moisture or heat rising. Open airflow.";
  }else if(curH>60||curT>20){
    msg="Fair: Grains safe. Keep an eye on oilseeds.";
  }else{
    msg="All safe: Cool and dry storage conditions.";
  }
  if(bad){v.className="bad";beep()}
  v.textContent=msg;
  renderTable();
}

function applyHistory(d){
  if(!d||!Array.isArray(d.hh)||!d.hh.length)return;
  var now=Date.now();
  if(d.iv)IV=d.iv;
  hh=d.hh.slice(-MAX);
  th=d.th.slice(-MAX);
  ts=[];
  for(var i=0;i<hh.length;i++)ts.push(now-(hh.length-1-i)*IV);
  curH=d.h!==undefined?d.h:hh[hh.length-1];
  curT=d.t!==undefined?d.t:th[th.length-1];
  saveLocal();
  showStats(d);
  drawAll();
}

function fetchHistory(){
  fetch("/history").then(function(r){return r.json()})
    .then(function(d){lastMsg=Date.now();applyHistory(d)})
    .catch(function(){});
}

function push(a,v){a.push(v);if(a.length>MAX)a.shift()}
function connect(){
  if(sock){sock.onmessage=sock.onopen=sock.onclose=null;
    try{sock.close()}catch(e){}}
  var host=location.hostname||"192.168.4.1";
  sock=new WebSocket("ws://"+host+":81/");
  lastMsg=Date.now();
  sock.onopen=function(){
    $("link").textContent="● Live";
    $("link").className="dot ok";
    sock.send("H");
  };
  sock.onmessage=function(e){
    var d;try{d=JSON.parse(e.data)}catch(err){return}
    var now=Date.now();lastMsg=now;
    $("link").textContent="● Live";
    $("link").className="dot ok";
    if(d.iv)IV=d.iv;
    if(Array.isArray(d.hh)){
      applyHistory(d);
    }else if(d.rst){
      showStats(d);
    }else{
      curH=d.h;curT=d.t;
      push(hh,d.h);push(th,d.t);push(ts,now);
      saveLocal();
      showStats(d);
      drawAll();
    }
  };
  sock.onclose=function(){
    $("link").textContent="○ Offline";
    $("link").className="dot";
  };
}

setInterval(function(){
  if(!lastMsg)return;
  var s=Math.round((Date.now()-lastMsg)/1000);
  $("ago").textContent=s+"s ago";
  if(s>8){
    $("link").textContent="○ Offline";
    $("link").className="dot";
    connect();
  }
},1000);

function tickClock(){
  var n=new Date();
  $("clock").textContent=n.toLocaleDateString("en-IN",
    {day:"2-digit",month:"short"})+" "+n.toLocaleTimeString("en-IN");
}

$("ip").textContent=location.hostname||"192.168.4.1";
try{
  if(localStorage.getItem("theme")==="dark"){
    document.documentElement.className="dark";
    $("themeBtn").textContent="Light";
  }
}catch(e){}
readColors();

$("themeBtn").onclick=function(){
  var dk=document.documentElement.classList.toggle("dark");
  this.textContent=dk?"Light":"Dark";
  try{localStorage.setItem("theme",dk?"dark":"light")}catch(e){}
  readColors();drawAll();
};
$("alarmBtn").onclick=function(){
  alarmOn=!alarmOn;
  this.textContent=alarmOn?"Alarm: On":"Alarm: Off";
  this.classList.toggle("on",alarmOn);
  if(alarmOn){
    try{
      var AC=window.AudioContext||window.webkitAudioContext;
      if(!audioCtx)audioCtx=new AC();
      if(audioCtx.state==="suspended")audioCtx.resume();
    }catch(e){}
  }
};
$("csvBtn").onclick=exportCSV;
$("rstBtn").onclick=function(){
  if(sock&&sock.readyState===1)sock.send("R");
};
$("tabH").onclick=function(){mode="h";renderTable()};
$("tabT").onclick=function(){mode="t";renderTable()};
$("q").oninput=function(){filterQ=this.value;renderTable()};
document.querySelectorAll(".pill").forEach(function(b){
  b.onclick=function(){
    document.querySelectorAll(".pill").forEach(function(x){
      x.classList.remove("on");
    });
    b.classList.add("on");
    filterS=b.getAttribute("data-f");
    renderTable();
  };
});

window.onresize=drawAll;
bindInspect("gh");bindInspect("gt");
loadLocal();
showStats({});
drawAll();
tickClock();setInterval(tickClock,1000);
fetchHistory();
connect();
</script>
</body>
</html>)=====";

String histJson(const int16_t* a) {
  String s;
  s.reserve(total * 6 + 4);
  s = "[";
  for (int i = 0; i < total; i++) {
    int16_t v = a[(head - total + i + MAX_POINTS) % MAX_POINTS];
    if (i) s += ',';
    if (v == INT16_MIN) s += "null";
    else {
      char buf[10];
      snprintf(buf, sizeof(buf), "%.1f", v / 10.0f);
      s += buf;
    }
  }
  s += ']';
  return s;
}

size_t buildLiveJson(char* buf, size_t len, bool closeObj) {
  char sh[10], st[10], shn[10], shx[10], stn[10], stx[10];
  fmtNum(sh, sizeof(sh), humidity);
  fmtNum(st, sizeof(st), temperature);
  fmtNum(shn, sizeof(shn), hMin);
  fmtNum(shx, sizeof(shx), hMax);
  fmtNum(stn, sizeof(stn), tMin);
  fmtNum(stx, sizeof(stx), tMax);
  return snprintf(
    buf, len,
    "{\"h\":%s,\"t\":%s,\"up\":%lu,\"iv\":%lu,"
    "\"hmin\":%s,\"hmax\":%s,\"tmin\":%s,\"tmax\":%s%s",
    sh, st, millis() / 1000UL, READ_INTERVAL_MS,
    shn, shx, stn, stx, closeObj ? "}" : ""
  );
}

String buildHistoryJson() {
  char headBuf[140];
  buildLiveJson(headBuf, sizeof(headBuf), false);
  String j;
  j.reserve(2400);
  j = headBuf;
  j += ",\"hh\":";
  j += histJson(hHist);
  j += ",\"th\":";
  j += histJson(tHist);
  j += '}';
  return j;
}

void updateMinMax() {
  if (!isnan(humidity)) {
    if (isnan(hMin) || humidity < hMin) hMin = humidity;
    if (isnan(hMax) || humidity > hMax) hMax = humidity;
  }
  if (!isnan(temperature)) {
    if (isnan(tMin) || temperature < tMin) tMin = temperature;
    if (isnan(tMax) || temperature > tMax) tMax = temperature;
  }
}

void resetMinMax() {
  hMin = hMax = humidity;
  tMin = tMax = temperature;
  char live[150];
  size_t n = buildLiveJson(live, sizeof(live), false);
  snprintf(live + n, sizeof(live) - n, ",\"rst\":1}");
  ws.broadcastTXT(live);
}

void onSocket(uint8_t client, WStype_t type, uint8_t* payload, size_t len) {
  if (type == WStype_CONNECTED) {
    char live[140];
    buildLiveJson(live, sizeof(live), true);
    ws.sendTXT(client, live);
    return;
  }
  if (type == WStype_TEXT && len >= 1) {
    if (payload[0] == 'R') resetMinMax();
    else if (payload[0] == 'H') {
      String j = buildHistoryJson();
      ws.sendTXT(client, j);
    }
  }
}

void saveHistory() {
  hHist[head] = isnan(humidity) ? INT16_MIN : (int16_t)lroundf(humidity * 10);
  tHist[head] = isnan(temperature) ? INT16_MIN : (int16_t)lroundf(temperature * 10);
  head = (head + 1) % MAX_POINTS;
  if (total < MAX_POINTS) total++;
}

void showLCD() {
  char line[17];
  lcd.setCursor(0, 0);
  if (isnan(humidity) || isnan(temperature)) {
    lcd.print("Sensor Error!   ");
    lcd.setCursor(0, 1);
    lcd.print("Check DHT22 (D5)");
    return;
  }
  snprintf(line, sizeof(line), "H:%4.1f%% T:%4.1fC", humidity, temperature);
  lcd.print(line);

  lcd.setCursor(0, 1);
  if (showIpLine) {
    lcd.print("IP: 192.168.4.1 ");
  } else {
    float dp = calcDewPoint(temperature, humidity);
    const char* status = (humidity > 70 || temperature > 30) ? "DANGER"
                       : (humidity > 65 || temperature > 25) ? "WATCH"
                       : "OK";
    if (isnan(dp)) snprintf(line, sizeof(line), "DP:--.-C %-7s", status);
    else snprintf(line, sizeof(line), "DP:%4.1fC %-7s", dp, status);
    lcd.print(line);
  }
}

void readSensor() {
  humidity = dht.readHumidity();
  temperature = dht.readTemperature();
  updateMinMax();
  saveHistory();
  showLCD();

  char live[140];
  buildLiveJson(live, sizeof(live), true);
  ws.broadcastTXT(live);
}

void setup() {
  pinMode(LED_PIN, OUTPUT);
  digitalWrite(LED_PIN, LOW);
  Serial.begin(115200);
  Wire.begin(D2, D1);
  lcd.init();
  lcd.backlight();
  lcd.print("Starting WiFi...");
  dht.begin();

  WiFi.mode(WIFI_AP);
  WiFi.softAP(AP_NAME, AP_PASS);
  Serial.print("\nOpen: http://");
  Serial.println(WiFi.softAPIP());

  server.on("/", []() {
    server.send_P(200, "text/html; charset=utf-8", PAGE);
  });
  server.on("/history", []() {
    String j = buildHistoryJson();
    server.send(200, "application/json", j);
  });
  server.on("/api", []() {
    char live[140];
    buildLiveJson(live, sizeof(live), true);
    server.send(200, "application/json", live);
  });
  server.onNotFound([]() {
    server.sendHeader("Location", "/");
    server.send(302, "text/plain", "");
  });

  server.begin();
  ws.begin();
  ws.onEvent(onSocket);

  delay(2000);
  lcd.clear();
  readSensor();
  lastRead = lastLcdFlip = millis();
}

void loop() {
  server.handleClient();
  ws.loop();

  unsigned long now = millis();
  updateLed(now);
  if (now - lastRead >= READ_INTERVAL_MS) {
    lastRead = now;
    readSensor();
  }
  if (now - lastLcdFlip >= 4000UL) {
    lastLcdFlip = now;
    showIpLine = !showIpLine;
    showLCD();
  }
}

// SPDX-License-Identifier: GPL-2.0-or-later
/* qjs_extra.js - APIs que faltaban en el QuickJS del Cipó y que las webs reales comprueban al arrancar
 * (docs/cipo-web-real.md): Intl, CSS.escape/supports, DOMParser, TreeWalker/NodeIterator, MessageChannel,
 * BroadcastChannel (sin otras pestañas), crypto.getRandomValues/randomUUID, structuredClone y un
 * customElements mínimo. Se evalúa después de qjs_dom.js. Intl, DOMParser y TreeWalker vienen del motor
 * antiguo (js_base.js), con los pocos ayudantes que usan definidos aquí. */
function __vetor(v) { return Array.from(v); }
function __def(o, p) { Object.keys(p).forEach(function (k) { Object.defineProperty(o, k, { value: p[k], writable: true, configurable: true, enumerable: false }); }); }
// ---- Intl (en, pt, es, fr, de, it e similares: separadores, plural, datas)
var Intl=(function(){
function loc(l){if(Array.isArray(l))l=l[0];l=l?String(l):(navigator.language||'en-US');return l}
function sep(l){var b=l.slice(0,2);if(b=='en'||b=='ja'||b=='zh'||b=='ko'||b=='he'||l=='es-MX')return[',','.'];if(b=='fr')return['\u202f',','];if(b=='de'&&/CH/.test(l))return['\u2019','.'];if(b=='pt'||b=='es'||b=='de'||b=='it'||b=='nl'||b=='da'||b=='id'||b=='tr')return['.',','];if(b=='ru'||b=='pl'||b=='cs'||b=='sv'||b=='fi'||b=='nb'||b=='uk')return['\u00a0',','];return[',','.']}
var SIMB={USD:'$',EUR:'\u20ac',BRL:'R$',GBP:'\u00a3',JPY:'\u00a5',CNY:'CN\u00a5',INR:'\u20b9',KRW:'\u20a9',MXN:'MX$',CAD:'CA$',AUD:'A$',CHF:'CHF',RUB:'RUB'};
function NumberFormat(l,o){if(!(this instanceof NumberFormat))return new NumberFormat(l,o);o=o||{};this.l=loc(l);this.o=o;var cur=o.style=='currency',d=cur?(o.currency=='JPY'||o.currency=='KRW'?0:2):0;this.mn=o.minimumFractionDigits!==undefined?o.minimumFractionDigits:o.style=='percent'?0:d;this.mx=o.maximumFractionDigits!==undefined?Math.max(o.maximumFractionDigits,this.mn):o.style=='percent'?Math.max(this.mn,0):cur?Math.max(this.mn,d):Math.max(this.mn,3)}
function grupo(s,g){var r='';while(s.length>3){r=g+s.slice(-3)+r;s=s.slice(0,-3)}return s+r}
NumberFormat.prototype.format=function(n){var o=this.o,l=this.l,sp=sep(l),neg;if(typeof n=='bigint')n=Number(n);n=Number(n);if(n!==n)return'NaN';if(o.style=='percent')n*=100;neg=n<0||(n===0&&1/n<0&&o.signDisplay=='negative');n=Math.abs(n);var t;
if(!isFinite(n))t='\u221e';else if(o.notation=='compact'){var u=['','K','M','B','T'],i=0;while(n>=1000&&i<4){n/=1000;i++}var v=n<100&&i?Math.round(n*10)/10:Math.round(n);t=String(v).replace('.',sp[1])+u[i]}
else{if(o.maximumSignificantDigits){n=Number(n.toPrecision(o.maximumSignificantDigits))}var f=n.toFixed(this.mx);if(this.mx>this.mn){f=f.replace(/0+$/,'');var p=f.split('.')[1]||'';while(p.length<this.mn)p+='0';f=f.split('.')[0]+(p?'.'+p:'')}var a=f.split('.');if(o.minimumIntegerDigits)while(a[0].length<o.minimumIntegerDigits)a[0]='0'+a[0];t=(o.useGrouping===false?a[0]:grupo(a[0],a[0].length<5&&(l.slice(0,2)=='es'||l.slice(0,2)=='pl')?'':sp[0]))+(a[1]?sp[1]+a[1]:'')}
if(o.style=='percent')t=l.slice(0,2)=='en'?t+'%':t+'\u00a0%';
if(o.style=='currency'){var c=o.currency?String(o.currency).toUpperCase():'USD',sy=o.currencyDisplay=='code'?c:SIMB[c]||c;var b=l.slice(0,2);t=b=='en'||l=='es-MX'||b=='ja'||b=='zh'||b=='ko'?sy+t:b=='pt'?sy+'\u00a0'+t:t+'\u00a0'+sy}
if(o.style=='unit'&&o.unit)t+=' '+o.unit;return(neg?'-':o.signDisplay=='always'||o.signDisplay=='exceptZero'&&n?'+':'')+t};
NumberFormat.prototype.formatToParts=function(n){return[{type:'literal',value:this.format(n)}]};NumberFormat.prototype.resolvedOptions=function(){return{locale:this.l,numberingSystem:'latn',style:this.o.style||'decimal',minimumFractionDigits:this.mn,maximumFractionDigits:this.mx,useGrouping:'auto'}};
var MES={en:['January','February','March','April','May','June','July','August','September','October','November','December'],pt:['janeiro','fevereiro','mar\u00e7o','abril','maio','junho','julho','agosto','setembro','outubro','novembro','dezembro'],es:['enero','febrero','marzo','abril','mayo','junio','julio','agosto','septiembre','octubre','noviembre','diciembre'],fr:['janvier','f\u00e9vrier','mars','avril','mai','juin','juillet','ao\u00fbt','septembre','octobre','novembre','d\u00e9cembre'],de:['Januar','Februar','M\u00e4rz','April','Mai','Juni','Juli','August','September','Oktober','November','Dezember']};
var DIA={en:['Sunday','Monday','Tuesday','Wednesday','Thursday','Friday','Saturday'],pt:['domingo','segunda-feira','ter\u00e7a-feira','quarta-feira','quinta-feira','sexta-feira','s\u00e1bado'],es:['domingo','lunes','martes','mi\u00e9rcoles','jueves','viernes','s\u00e1bado'],fr:['dimanche','lundi','mardi','mercredi','jeudi','vendredi','samedi'],de:['Sonntag','Montag','Dienstag','Mittwoch','Donnerstag','Freitag','Samstag']};
function z(n){return(n<10?'0':'')+n}
function DateTimeFormat(l,o){if(!(this instanceof DateTimeFormat))return new DateTimeFormat(l,o);this.l=loc(l);o=o||{};this.o=o}
DateTimeFormat.prototype.format=function(d){d=d===undefined?new Date:new Date(+d);if(isNaN(d))throw new RangeError('Invalid time value');var o=this.o,l=this.l,b=l.slice(0,2),utc=o.timeZone=='UTC',g=function(m){return utc?d['getUTC'+m]():d['get'+m]()};
var Y=g('FullYear'),M=g('Month'),Dd=g('Date'),h=g('Hours'),mi=g('Minutes'),se=g('Seconds'),wd=g('Day'),mes=MES[b]||MES.en,dia=DIA[b]||DIA.en,h12=o.hour12!==undefined?o.hour12:b=='en';
var temData=o.year||o.month||o.day||o.weekday||o.dateStyle,temHora=o.hour||o.minute||o.second||o.timeStyle;if(!temData&&!temHora)temData=1;
var ds=o.dateStyle,data='',hora='';
if(temData){if(ds=='full'||ds=='long'||o.month=='long'||o.month=='short'){var mn=o.month=='short'||ds=='medium'?mes[M].slice(0,3):mes[M];data=b=='en'?mn+' '+Dd+', '+Y:Dd+' de '+mn+' de '+Y;if(b=='de'||b=='fr')data=Dd+(b=='de'?'. ':' ')+mn+' '+Y;if(ds=='full'||o.weekday)data=(o.weekday=='short'?dia[wd].slice(0,3):dia[wd])+', '+data}
else if(o.month&&!o.day&&!o.year)data=o.month=='2-digit'?z(M+1):String(M+1);else if(o.year&&!o.month&&!o.day)data=String(Y);
else{var dd=o.day=='2-digit'||ds=='short'&&b!='en'?z(Dd):Dd,mm=o.month=='2-digit'?z(M+1):b=='en'?M+1:z(M+1),yy=o.year=='2-digit'||ds=='short'&&b=='en'?String(Y).slice(-2):Y;if(b!='en'&&!o.month&&!o.day)dd=z(Dd);data=b=='en'?mm+'/'+dd+'/'+yy:b=='de'?dd+'.'+mm+'.'+yy:dd+'/'+mm+'/'+yy}}
if(temHora){var hh=h12?(h%12||12):z(h);hora=hh+':'+z(mi)+(o.second||o.timeStyle=='medium'||o.timeStyle=='long'||!o.hour&&!o.minute?':'+z(se):'')+(h12?' '+(h<12?'AM':'PM'):'')}
return data&&hora?data+(b=='en'?', ':' '+(b=='pt'?'':'')) +hora:data||hora};
DateTimeFormat.prototype.formatToParts=function(d){return[{type:'literal',value:this.format(d)}]};DateTimeFormat.prototype.resolvedOptions=function(){var tz='UTC';try{tz=this.o.timeZone||'UTC'}catch(e){}return{locale:this.l,calendar:'gregory',numberingSystem:'latn',timeZone:tz}};DateTimeFormat.prototype.formatRange=function(a,b){return this.format(a)+' \u2013 '+this.format(b)};
function PluralRules(l,o){if(!(this instanceof PluralRules))throw new TypeError("Constructor Intl.PluralRules requires 'new'");this.l=loc(l);this.o=o||{}}
PluralRules.prototype.select=function(n){n=Number(n);var b=this.l.slice(0,2);if(this.o.type=='ordinal'){if(b!='en')return'other';var a=n%10,c=n%100;return a==1&&c!=11?'one':a==2&&c!=12?'two':a==3&&c!=13?'few':'other'}if(b=='pt'||b=='fr')return n>=0&&n<2&&(b=='fr'||Math.floor(n)<=1)?'one':'other';if(b=='ru'||b=='uk'||b=='pl'){var a=n%10,c=n%100;if(n%1)return'other';return a==1&&c!=11?'one':a>=2&&a<=4&&(c<12||c>14)?'few':'many'}if(b=='ja'||b=='zh'||b=='ko')return'other';return n===1?'one':'other'};
PluralRules.prototype.resolvedOptions=function(){return{locale:this.l,type:this.o.type||'cardinal'}};
function Collator(l,o){if(!(this instanceof Collator))return new Collator(l,o);this.l=loc(l);this.o=o||{};var self=this;this.compare=function(a,b){return self.__cmp(a,b)}}
Collator.prototype.__cmp=function(a,b){a=String(a);b=String(b);var o=this.o,f=function(s){s=s.normalize('NFD');if(o.sensitivity=='base'||o.sensitivity=='accent')s=s.toLowerCase();if(o.sensitivity=='base')s=s.replace(/[\u0300-\u036f]/g,'');return s};var x=f(a),y=f(b);if(o.numeric){var r=/(\d+)|(\D+)/g,p=x.match(r)||[],q=y.match(r)||[];for(var i=0;i<Math.min(p.length,q.length);i++){var u=p[i],v=q[i];if(/\d/.test(u[0])&&/\d/.test(v[0])){if(+u!=+v)return+u<+v?-1:1}else if(u!=v)return __lc(u,v)}return p.length-q.length<0?-1:p.length>q.length?1:0}return __lc(x,y)};
Collator.prototype.resolvedOptions=function(){return{locale:this.l,usage:'sort',sensitivity:this.o.sensitivity||'variant'}};
function Segmenter(l,o){if(!(this instanceof Segmenter))throw new TypeError("Constructor Intl.Segmenter requires 'new'");this.l=loc(l);this.g=(o&&o.granularity)||'grapheme'}
Segmenter.prototype.segment=function(s){s=String(s);var r=[],g=this.g;if(g=='grapheme'){var i=0;__vetor(s).forEach(function(c){if(r.length&&/^[\u0300-\u036f\u200d\ufe0f\u{1F3FB}-\u{1F3FF}]/u.test(c)||r.length&&r[r.length-1].segment.slice(-1)=='\u200d'){r[r.length-1].segment+=c}else r.push({segment:c,index:i,input:s});i+=c.length})}else{var re=g=='word'?/[\p{L}\p{N}_']+|\s+|[^\p{L}\p{N}_'\s]/gu:/[^.!?]+[.!?]*\s*/g,m;while(m=re.exec(s)){var x={segment:m[0],index:m.index,input:s};if(g=='word')x.isWordLike=/[\p{L}\p{N}]/u.test(m[0]);r.push(x)}}r.containing=function(i){for(var k=0;k<r.length;k++)if(i>=r[k].index&&i<r[k].index+r[k].segment.length)return r[k]};return r};
function RelativeTimeFormat(l,o){if(!(this instanceof RelativeTimeFormat))throw new TypeError("Constructor Intl.RelativeTimeFormat requires 'new'");this.l=loc(l);this.o=o||{}}
RelativeTimeFormat.prototype.format=function(v,u){u=String(u).replace(/s$/,'');var b=this.l.slice(0,2),n=Math.abs(v),P={pt:{second:'segundo',minute:'minuto',hour:'hora',day:'dia',week:'semana',month:'m\u00eas',year:'ano'}};if(this.o.numeric=='auto'&&n==1&&u=='day')return b=='pt'?(v<0?'ontem':'amanh\u00e3'):(v<0?'yesterday':'tomorrow');if(this.o.numeric=='auto'&&v==0)return b=='pt'?'agora':'now';if(b=='pt'){var w=P.pt[u]||u;w=n==1?w:w=='m\u00eas'?'meses':w+'s';return v<0?'h\u00e1 '+n+' '+w:'em '+n+' '+w}var w=n==1?u:u+'s';return v<0?n+' '+w+' ago':'in '+n+' '+w};
function ListFormat(l,o){if(!(this instanceof ListFormat))throw new TypeError("Constructor Intl.ListFormat requires 'new'");this.l=loc(l);this.o=o||{}}
ListFormat.prototype.format=function(a){a=__vetor(a).map(String);var b=this.l.slice(0,2),e=this.o.type=='disjunction'?(b=='pt'||b=='es'?' o ':b=='fr'?' ou ':' or '):(b=='pt'?' e ':b=='es'?' y ':b=='fr'?' et ':b=='de'?' und ':' and ');if(this.o.type=='disjunction'&&b=='pt')e=' ou ';if(a.length<2)return a.join('');return a.slice(0,-1).join(', ')+(b=='en'&&a.length>2?','+e:e)+a[a.length-1]};
function DisplayNames(l,o){this.l=loc(l);this.o=o||{}}DisplayNames.prototype.of=function(c){return c};
function Locale(t){if(!(this instanceof Locale))throw new TypeError("Constructor Intl.Locale requires 'new'");t=String(t);var p=t.split('-');this.baseName=t;this.language=p[0];this.region=p[1]&&p[1].length==2?p[1]:undefined}Locale.prototype.toString=function(){return this.baseName};Locale.prototype.maximize=Locale.prototype.minimize=function(){return this};
[NumberFormat,DateTimeFormat,PluralRules,Collator,Segmenter,RelativeTimeFormat,ListFormat,DisplayNames].forEach(function(F){F.supportedLocalesOf=function(l){return l===undefined?[]:[].concat(l)}});
return{NumberFormat:NumberFormat,DateTimeFormat:DateTimeFormat,PluralRules:PluralRules,Collator:Collator,Segmenter:Segmenter,RelativeTimeFormat:RelativeTimeFormat,ListFormat:ListFormat,DisplayNames:DisplayNames,Locale:Locale,getCanonicalLocales:function(l){return l===undefined?[]:[].concat(l)},supportedValuesOf:function(){return[]}}})();
Intl[Symbol.toStringTag]='Intl';
function __lc(a,b){a=String(a);b=String(b);var x=a.normalize('NFD').replace(/[\u0300-\u036f]/g,''),y=b.normalize('NFD').replace(/[\u0300-\u036f]/g,''),xl=x.toLowerCase(),yl=y.toLowerCase();if(xl!=yl)return xl<yl?-1:1;if(x!=y)return x<y?1:-1;return a<b?-1:a>b?1:0}
String.prototype.localeCompare=function(o,l,op){return l||op?new Intl.Collator(l,op).compare(this,o):__lc(this,o)};
Number.prototype.toLocaleString=function(l,o){return new Intl.NumberFormat(l,o).format(this)};
BigInt.prototype.toLocaleString=function(l,o){return new Intl.NumberFormat(l,o).format(this)};
Array.prototype.toLocaleString=function(l,o){return this.map(function(x){return x==null?'':x.toLocaleString(l,o)}).join(',')};
Date.prototype.toLocaleDateString=function(l,o){o=o||{};if(!o.year&&!o.month&&!o.day&&!o.dateStyle&&!o.weekday)o=Object.assign({year:'numeric',month:'numeric',day:'numeric'},o);return new Intl.DateTimeFormat(l,o).format(this)};
Date.prototype.toLocaleTimeString=function(l,o){o=o||{};if(!o.hour&&!o.minute&&!o.timeStyle)o=Object.assign({hour:'numeric',minute:'2-digit',second:'2-digit'},o);return new Intl.DateTimeFormat(l,o).format(this)};
Date.prototype.toLocaleString=function(l,o){o=o||{};if(!o.year&&!o.month&&!o.day&&!o.hour&&!o.dateStyle&&!o.timeStyle)o=Object.assign({year:'numeric',month:'numeric',day:'numeric',hour:'numeric',minute:'2-digit',second:'2-digit'},o);return new Intl.DateTimeFormat(l,o).format(this)};
function DOMParser(){}DOMParser.prototype.parseFromString=function(t,tipo){var d=document.implementation&&document.implementation.createHTMLDocument?document.implementation.createHTMLDocument(''):null;var r=document.createElement('html');r.innerHTML=String(t).replace(/^[\s\S]*?<html[^>]*>/i,'').replace(/<\/html>[\s\S]*$/i,'');var o={documentElement:r,nodeType:9,contentType:tipo||'text/html',querySelector:function(s){return r.querySelector(s)},querySelectorAll:function(s){return r.querySelectorAll(s)},getElementById:function(i){return r.querySelector('#'+CSS.escape(i))},getElementsByTagName:function(n){return r.getElementsByTagName(n)},getElementsByClassName:function(n){return r.getElementsByClassName(n)},createElement:function(n){return document.createElement(n)}};Object.defineProperty(o,'body',{get:function(){return r.querySelector('body')||r}});Object.defineProperty(o,'head',{get:function(){return r.querySelector('head')}});Object.defineProperty(o,'title',{get:function(){var x=r.querySelector('title');return x?x.textContent:''}});o.childNodes=[r];o.firstChild=r;return o};
if(typeof CSS=='undefined')var CSS={};if(!CSS.escape)CSS.escape=function(s){return String(s).replace(/([^\w-])/g,'\\$1').replace(/^(\d)/,'\\3$1 ')};if(!CSS.supports)CSS.supports=function(){return true};
function __tw(raiz,mostra,filtro,iter){mostra=mostra===undefined?0xFFFFFFFF:mostra>>>0;function aceita(n){if(!(mostra&(1<<(n.nodeType-1))))return 3;if(!filtro)return 1;return typeof filtro=='function'?filtro(n):filtro.acceptNode(n)}
function prox(n,fundo){if(fundo&&n.firstChild)return n.firstChild;while(n&&n!==raiz){if(n.nextSibling)return n.nextSibling;n=n.parentNode}return null}
function ant(n){if(n===raiz)return null;if(n.previousSibling){n=n.previousSibling;while(n.lastChild)n=n.lastChild;return n}return n.parentNode}
var w={root:raiz,whatToShow:mostra,filter:filtro||null,currentNode:raiz,
nextNode:function(){var n=this.currentNode,f=true;for(;;){n=prox(n,f);f=true;if(!n)return null;var a=aceita(n);if(a==1){this.currentNode=n;return n}if(a==2&&!iter){f=false}}},
previousNode:function(){var n=this.currentNode;for(;;){n=ant(n);if(!n||n===raiz&&iter)return null;if(aceita(n)==1){this.currentNode=n;return n}if(n===raiz)return null}},
parentNode:function(){var n=this.currentNode;while(n&&n!==raiz){n=n.parentNode;if(n&&aceita(n)==1){this.currentNode=n;return n}}return null},
firstChild:function(){var n=this.currentNode.firstChild;while(n){if(aceita(n)==1){this.currentNode=n;return n}n=n.nextSibling}return null},
lastChild:function(){var n=this.currentNode.lastChild;while(n){if(aceita(n)==1){this.currentNode=n;return n}n=n.previousSibling}return null},
nextSibling:function(){var n=this.currentNode.nextSibling;while(n){if(aceita(n)==1){this.currentNode=n;return n}n=n.nextSibling}return null},
previousSibling:function(){var n=this.currentNode.previousSibling;while(n){if(aceita(n)==1){this.currentNode=n;return n}n=n.previousSibling}return null}};
if(iter){w.referenceNode=raiz;w.nextNode=(function(f){return function(){var r=f.call(this);if(r)this.referenceNode=r;return r}})(w.nextNode)}return w}
document.createTreeWalker=function(r,m,f){return __tw(r,m,f,0)};document.createNodeIterator=function(r,m,f){return __tw(r,m,f,1)};

// ---- MessageChannel: entrega asíncrona (tarea nueva) del evento message
(function (g) {
  function Puerto() { this.__par = null; this.onmessage = null; this.__ls = []; this.__cerrado = false; }
  Puerto.prototype.addEventListener = function (t, f) { if (t === 'message' && this.__ls.indexOf(f) < 0) this.__ls.push(f); };
  Puerto.prototype.removeEventListener = function (t, f) { var i = this.__ls.indexOf(f); if (i >= 0) this.__ls.splice(i, 1); };
  Puerto.prototype.start = function () {};
  Puerto.prototype.close = function () { this.__cerrado = true; };
  Puerto.prototype.postMessage = function (d) {
    var p = this.__par; if (!p || p.__cerrado) return;
    var v = g.structuredClone(d);
    setTimeout(function () {
      var e = { type: 'message', data: v, origin: '', lastEventId: '', source: null, ports: [], target: p, currentTarget: p };
      if (typeof p.onmessage === 'function') p.onmessage(e);
      p.__ls.slice().forEach(function (f) { f.call(p, e); });
    }, 0);
  };
  g.MessagePort = Puerto;
  g.MessageChannel = function MessageChannel() { this.port1 = new Puerto(); this.port2 = new Puerto(); this.port1.__par = this.port2; this.port2.__par = this.port1; };
  g.MessageEvent = g.MessageEvent || function MessageEvent(t, o) { o = o || {}; this.type = t; this.data = o.data; this.origin = o.origin || ''; };
  g.BroadcastChannel = function BroadcastChannel(n) { this.name = n; this.onmessage = null; };
  g.BroadcastChannel.prototype.postMessage = function () {};
  g.BroadcastChannel.prototype.close = function () {};
  g.BroadcastChannel.prototype.addEventListener = function () {};
  g.BroadcastChannel.prototype.removeEventListener = function () {};

  // ---- structuredClone (JSON ampliado: Date, Map, Set, RegExp, ArrayBuffer, ciclos)
  g.structuredClone = function structuredClone(v) {
    var vistos = new Map();
    function c(x) {
      if (typeof x === 'function' || typeof x === 'symbol') throw new g.DOMException((typeof x === 'function' ? 'function' : 'Symbol') + ' could not be cloned.', 'DataCloneError');
      if (x === null || typeof x !== 'object') return x;
      if (vistos.has(x)) return vistos.get(x);
      var r;
      if (x instanceof Date) return new Date(x.getTime());
      if (x instanceof RegExp) return new RegExp(x.source, x.flags);
      if (x instanceof ArrayBuffer) return x.slice(0);
      if (ArrayBuffer.isView(x)) return new x.constructor(x.buffer.slice(0), x.byteOffset, x.length);
      if (x instanceof Map) { r = new Map(); vistos.set(x, r); x.forEach(function (b, a) { r.set(c(a), c(b)); }); return r; }
      if (x instanceof Set) { r = new Set(); vistos.set(x, r); x.forEach(function (a) { r.add(c(a)); }); return r; }
      if (Array.isArray(x)) { r = []; vistos.set(x, r); for (var i = 0; i < x.length; i++) r[i] = c(x[i]); return r; }
      if (x instanceof Error) { r = new x.constructor(x.message); return r; }
      r = {}; vistos.set(x, r);
      Object.keys(x).forEach(function (k) { r[k] = c(x[k]); });
      return r;
    }
    return c(v);
  };

  // ---- crypto: números aleatorios (Math.random: sin garantías criptográficas) y UUID v4
  if (!g.crypto) {
    g.crypto = {
      getRandomValues: function (a) { var n = a.byteLength; var u = new Uint8Array(a.buffer, a.byteOffset, n); for (var i = 0; i < n; i++) u[i] = Math.floor(Math.random() * 256); return a; },
      randomUUID: function () { return 'xxxxxxxx-xxxx-4xxx-yxxx-xxxxxxxxxxxx'.replace(/[xy]/g, function (c) { var r = Math.floor(Math.random() * 16); return (c === 'x' ? r : (r & 3) | 8).toString(16); }); },
      subtle: undefined
    };
  }

  // ---- customElements mínimo: registra y consulta; no mejora los elementos ya existentes (no hay Shadow DOM)
  if (!g.customElements) {
    var reg = {}, esperas = {};
    g.customElements = {
      define: function (n, C) {
        n = String(n);
        if (!/^[a-z][^A-Z\s]*-[^A-Z\s]*$/.test(n)) throw new g.DOMException("'" + n + "' is not a valid custom element name", 'SyntaxError');
        if (reg[n]) throw new g.DOMException("'" + n + "' has already been used with this registry", 'NotSupportedError');
        reg[n] = C; if (esperas[n]) esperas[n](C);
      },
      get: function (n) { return reg[n]; },
      whenDefined: function (n) { return reg[n] ? Promise.resolve(reg[n]) : new Promise(function (r) { esperas[n] = r; }); },
      upgrade: function () {}
    };
  }
})(globalThis);

// ---- Piezas pequeñas de window, document y navigator que los scripts de arranque comprueban (sin comportamiento real)
(function (g) {
  var nav = g.navigator, doc = g.document;
  function fija(o, k, v) { if (o[k] === undefined) try { Object.defineProperty(o, k, { value: v, writable: true, configurable: true, enumerable: true }); } catch (e) {} }
  fija(g, 'name', ''); fija(g, 'isSecureContext', /^https:/.test(String(g.location && g.location.href))); fija(g, 'crossOriginIsolated', false);
  try { fija(g, 'origin', g.location.origin); } catch (e) {}
  fija(g, 'open', function () { return null; }); fija(g, 'print', function () {}); fija(g, 'focus', function () {}); fija(g, 'blur', function () {});
  fija(g, 'opener', null); fija(g, 'frames', g);
  fija(g, 'postMessage', function (d) {
    var v = g.structuredClone(d);
    setTimeout(function () { var e = new g.Event('message'); e.data = v; e.origin = g.origin || ''; e.source = g; g.dispatchEvent(e); }, 0);
  });
  fija(g, 'reportError', function (e) { try { console.log('reportError: ' + e); } catch (x) {} });
  fija(g, 'PerformanceObserver', function PerformanceObserver() { this.observe = function () {}; this.disconnect = function () {}; this.takeRecords = function () { return []; }; });
  g.PerformanceObserver.supportedEntryTypes = [];
  fija(g, 'DOMRectReadOnly', g.DOMRect); fija(g, 'DOMPoint', function DOMPoint(x, y, z, w) { this.x = x || 0; this.y = y || 0; this.z = z || 0; this.w = w === undefined ? 1 : w; });
  ['NodeList', 'HTMLCollection', 'NamedNodeMap', 'DOMTokenList', 'DocumentType', 'CSSStyleSheet', 'CSSStyleDeclaration', 'FileList', 'DataTransfer'].forEach(function (n) {
    if (g[n] === undefined) g[n] = function () { throw new TypeError('Illegal constructor'); };
  });
  ['TouchEvent', 'ClipboardEvent', 'DragEvent', 'PromiseRejectionEvent'].forEach(function (n) {
    if (g[n] === undefined) g[n] = function (t, o) { g.Event.call(this, t, o); };
  });
  if (nav) {
    fija(nav, 'hardwareConcurrency', 2); fija(nav, 'deviceMemory', 4);
    fija(nav, 'connection', { effectiveType: '4g', downlink: 10, rtt: 50, saveData: false, addEventListener: function () {}, removeEventListener: function () {} });
    fija(nav, 'permissions', { query: function () { return Promise.resolve({ state: 'denied', addEventListener: function () {}, onchange: null }); } });
    fija(nav, 'clipboard', { writeText: function () { return Promise.reject(new g.DOMException('Document is not focused.', 'NotAllowedError')); }, readText: function () { return Promise.reject(new g.DOMException('Read permission denied.', 'NotAllowedError')); } });
    fija(nav, 'mediaDevices', { enumerateDevices: function () { return Promise.resolve([]); }, getUserMedia: function () { return Promise.reject(new g.DOMException('Permission denied', 'NotAllowedError')); } });
    fija(nav, 'geolocation', { getCurrentPosition: function (ok, err) { if (err) setTimeout(function () { err({ code: 1, message: 'User denied Geolocation' }); }, 0); }, watchPosition: function () { return 0; }, clearWatch: function () {} });
    fija(nav, 'serviceWorker', undefined);
    fija(nav, 'share', undefined);
  }
  if (doc) {
    fija(doc, 'compatMode', 'CSS1Compat'); fija(doc, 'characterSet', 'UTF-8'); fija(doc, 'charset', 'UTF-8'); fija(doc, 'contentType', 'text/html'); fija(doc, 'dir', '');
    fija(doc, 'doctype', { nodeType: 10, name: 'html', publicId: '', systemId: '' });
    fija(doc, 'styleSheets', []); fija(doc, 'adoptedStyleSheets', []);
    fija(doc, 'fonts', { ready: Promise.resolve(), load: function () { return Promise.resolve([]); }, check: function () { return true; }, add: function () {}, delete: function () {}, forEach: function () {}, addEventListener: function () {}, removeEventListener: function () {}, status: 'loaded' });
    fija(doc, 'execCommand', function () { return false; });
    fija(doc, 'fullscreenElement', null); fija(doc, 'exitFullscreen', function () { return Promise.resolve(); });
    fija(doc, 'lastModified', '');
  }
  fija(g, 'FontFace', function FontFace(f, s) { this.family = f; this.source = s; this.status = 'unloaded'; this.load = function () { return Promise.resolve(this); }; });
})(globalThis);

// AnteceDengue – lógica do painel: dados ao vivo (WebSocket), velocímetros, gráficos, comandos
const $=id=>document.getElementById(id);
const esc=s=>String(s??'').replace(/[&<>"']/g,c=>({'&':'&amp;','<':'&lt;','>':'&gt;','"':'&quot;',"'":'&#39;'}[c]));
const nf=(v,d=1)=>v==null||isNaN(v)?'–':Number(v).toLocaleString('pt-BR',{minimumFractionDigits:d,maximumFractionDigits:d});
const now=()=>Date.now()/1000;
const hhmm=s=>new Date(s*1000).toLocaleTimeString('pt-BR',{hour:'2-digit',minute:'2-digit'});
const hhmmss=s=>new Date(s*1000).toLocaleTimeString('pt-BR');
const quando=s=>{const d=new Date(s*1000);return d.toDateString()==new Date().toDateString()?hhmmss(s):d.toLocaleDateString('pt-BR',{day:'2-digit',month:'2-digit'})+' '+hhmmss(s)};
const ago=s=>{s=Math.max(0,Math.round(s));return s<60?s+' s':s<3600?Math.floor(s/60)+' min':s<86400?(s/3600).toFixed(1).replace('.',',')+' h':Math.floor(s/86400)+' dias'};
async function j(u,o){const r=await fetch(u,o);if(!r.ok)throw new Error(await r.text());return r.json()}

const HIST_H=720;   // o painel abre com os últimos 30 dias guardados no servidor (antigos vêm resumidos)
let cur=null,hist=[],status='unknown',cfg={interval_s:null,rain_alert_mm:null};
// limites de temperatura: a placa informa os dela no "ack" (config.h do firmware); estes são só o padrão
let TEMP_ALTO=35,TEMP_ATENC=32;const RAIN_DEF=10;
function showLimites(){document.querySelectorAll('.tAl').forEach(e=>e.textContent=nf(TEMP_ALTO,0));document.querySelectorAll('.tAt').forEach(e=>e.textContent=nf(TEMP_ATENC,0))}
const tOf=d=>d.recv_ts||d.ts||d.timestamp||0;
const rainLim=()=>cfg.rain_alert_mm??RAIN_DEF;
const ivNow=()=>cfg.interval_s??10;
const last=()=>hist[hist.length-1];
const stale=()=>{const d=last();return !d||now()-tOf(d)>ivNow()*3+10};
const cap=s=>s.charAt(0).toUpperCase()+s.slice(1);
const css=v=>getComputedStyle(document.documentElement).getPropertyValue(v).trim();

// ---------- peças ----------
const PART={dht11:'Sensor DHT11',dht22:'Sensor DHT22',htu21d:'Sensor HTU21D',th_simulado:'Temp./umidade simulada',pluviometro:'Pluviômetro (potenciômetro)',lcd:'Tela LCD'};
const PART_DO={dht11:'temperatura e umidade',dht22:'temperatura e umidade',htu21d:'temperatura e umidade',pluviometro:'chuva',lcd:'mostra os valores na placa'};
const STATE={ok:['✅','funcionando','ok'],erro:['❌','não encontrado','bad'],instavel:['⚠️','mau contato','warn'],ausente:['❌','não encontrada','bad']};
const thBroken=d=>!!(d&&d.sensors&&Object.entries(d.sensors).some(([k,v])=>k!='pluviometro'&&k!='lcd'&&v!='ok'));

// ---------- risco (mesma regra do firmware) ----------
function risk(d){
  if(cfg.ativo===false)return{lvl:'off',t:'ESTAÇÃO DESATIVADA',p:'A placa está ligada e conectada, mas parada: não mede nem envia dados. Aperte "Ativar estação" para começar.'};
  if(!d)return{lvl:'none',t:'Aguardando dados',p:cfg.ativo?'Estação ativada. A primeira leitura chega em alguns segundos.':'Nenhuma leitura recebida ainda.'};
  if(stale())return{lvl:'off',t:'SEM DADOS',p:`Nenhuma leitura há ${ago(now()-tOf(d))}. A placa pode estar desligada, sem Wi-Fi ou sem conexão com o broker.`};
  const t=d.temperature_c,r=d.rainfall_mm??0,lim=rainLim(),why=[];
  if(d.fault)return{lvl:'f',t:'FALHA NO SENSOR',p:'O sensor de temperatura e umidade não está respondendo. O semáforo da placa fica em amarelo piscando até ele voltar.'};
  if(r>=lim)why.push(`chuva de ${nf(r)} mm na última leitura (limite: ${nf(lim)} mm)`);
  if(t!=null&&t>=TEMP_ALTO)why.push(`temperatura de ${nf(t)} °C (limite: ${TEMP_ALTO} °C)`);
  if(why.length)return{lvl:2,t:'RISCO PARA A DENGUE',p:cap(why.join(' e '))+'.'};
  if(r>0)why.push(`está chovendo: ${nf(r)} mm na última leitura`);
  if(t!=null&&t>=TEMP_ATENC)why.push(`temperatura alta: ${nf(t)} °C`);
  if(why.length)return{lvl:1,t:'ATENÇÃO',p:cap(why.join(' e '))+'.'};
  return{lvl:0,t:'SEM RISCO',p:'Sem chuva e temperatura normal.'};
}
function showRisk(){
  const k=risk(last());
  $('risk').className='risk '+(k.lvl===0?'l0':k.lvl===1?'l1':k.lvl===2?'l2':k.lvl==='f'?'lf':'');
  $('rt').textContent=k.t;$('rp').textContent=k.p;
  $('lr').className='r'+(k.lvl===2?' on':'');$('lg').className='g'+(k.lvl===0?' on':'');
  $('ly').className='y'+(k.lvl===1?' on':k.lvl==='f'?' on blink':'');
  const NV={0:'SEM RISCO',1:'ATENÇÃO',2:'RISCO',f:'FALHA'};
  $('nv').textContent=NV[k.lvl]??(cfg.ativo===false?'DESATIVADA':k.lvl==='off'?'SEM DADOS':'–');
  $('nv').className='nivel '+(k.lvl===0?'l0':k.lvl===1?'l1':k.lvl===2?'l2':k.lvl==='f'?'lf':'');
  showAtivo();
}
// ---------- ativar / desativar ----------
let ativoPend=0;
function showAtivo(){
  const b=$('ab'),on=cfg.ativo===true,off=status!='online';
  b.disabled=!cur||off||Date.now()<ativoPend;
  b.className='big'+(on?' sec':' on');
  b.textContent=off?'Estação offline':Date.now()<ativoPend?'Aguardando a placa…':on?'Desativar estação':'Ativar estação';
  $('abs').textContent=off?'Ligue a placa e espere ela conectar.':on?'Medindo e enviando dados.':cfg.ativo===false?'Parada: não mede nem envia.':'';
}
function toggleAtivo(){
  if(!cur)return;const a=cfg.ativo!==true;
  ativoPend=Date.now()+6000;showAtivo();setTimeout(showAtivo,6100);
  cmd({ativo:a},a?'Ativar estação':'Desativar estação');
}

// ---------- índice de clima favorável ao mosquito (indicador didático do projeto) ----------
// Pesos e faixas num lugar só, para o grupo ajustar. Só a chuva tem base forte na literatura para Recife.
const IDX={peso:{temp:.4,chuva:.4,umid:.2},chuvaMax:20,janela:3600};
function notaTemp(t){return t<18?0:t<25?(t-18)/7*100:t<=30?100:t<=35?100-(t-30)/5*40:t<=40?60-(t-35)/5*60:0}
function notaUmid(h){return h<=40?0:h>=80?100:(h-40)/40*100}
function idxClima(t,h,chuva1h){if(t==null||h==null)return null;
  return Math.round(IDX.peso.temp*notaTemp(t)+IDX.peso.chuva*Math.min(100,chuva1h/IDX.chuvaMax*100)+IDX.peso.umid*notaUmid(h))}
// chuva somada na janela (última hora) até cada leitura
function chuvaJanela(){const out=[];let j=0,acc=0;
  hist.forEach((h,i)=>{acc+=h.rainfall_mm||0;while(tOf(hist[j])<=tOf(h)-IDX.janela){acc-=hist[j].rainfall_mm||0;j++}out.push(Math.max(0,acc))});return out}

// ---------- velocímetros (verde / amarelo / vermelho) ----------
const EC={},GROUP='antece';
function ec(id){if(!EC[id]){EC[id]=echarts.init($(id));EC[id].group=GROUP}return EC[id]}
function trend(key){
  const v=hist.map(h=>h[key]).filter(x=>x!=null);if(v.length<4)return'';
  const a=v[v.length-1],prev=v.slice(-6,-1),m=prev.reduce((s,x)=>s+x,0)/prev.length,dl=a-m;
  return Math.abs(dl)<0.3?'→ estável':dl>0?'↑ subindo':'↓ caindo';
}
function gauge(id,v,min,max,cuts,unit,dec){
  // cuts = [fim da zona verde, fim da zona amarela] na mesma unidade do valor
  const f=x=>(x-min)/(max-min);
  ec(id).setOption({series:[{type:'gauge',min,max,startAngle:200,endAngle:-20,radius:'92%',center:['50%','56%'],splitNumber:4,
    axisLine:{lineStyle:{width:14,color:[[f(cuts[0]),css('--ok')],[f(cuts[1]),css('--warn')],[1,css('--bad')]]}},
    pointer:{width:5,length:'60%',itemStyle:{color:css('--tx')}},anchor:{show:true,size:11,itemStyle:{color:css('--tx')}},
    axisTick:{show:false},splitLine:{length:14,distance:-14,lineStyle:{color:'#fff',width:2}},
    axisLabel:{distance:18,color:css('--mut'),fontSize:10,formatter:x=>x==min||x==max?'':Math.round(x)},
    detail:{valueAnimation:true,offsetCenter:[0,'58%'],fontSize:22,fontWeight:700,color:v==null?css('--bad'):css('--tx'),
      formatter:x=>v==null?'sem leitura':nf(x,dec)+unit},
    title:{show:false},data:[{value:v==null?min:Math.max(min,Math.min(max,v))}]}]});
}
function zona(v,cuts,nomes){if(v==null)return'';const z=v<cuts[0]?0:v<cuts[1]?1:2;return`<b class="z${z}">${nomes[z]}</b>`}
function showGauges(){
  const d=last(),off=cfg.ativo===false||!d,bad=thBroken(d),lim=rainLim(),c1h=chuvaJanela();
  const t=off?null:d.temperature_c,h=off?null:d.relative_humidity,r=off?null:(d.rainfall_mm??0);
  const ix=off?null:idxClima(t,h,c1h[c1h.length-1]||0);
  const rMax=Math.max(20,Math.ceil(lim*2));
  gauge('gT',t,10,45,[TEMP_ATENC,TEMP_ALTO],' °C',1);
  gauge('gH',h,0,100,[40,80],' %',0);
  gauge('gR',r,0,rMax,[0.05,lim],' mm',1);
  gauge('gI',ix,0,100,[40,70],'',0);
  const sep=(a,b)=>[a,b].filter(Boolean).join(' · ');
  $('gTs').innerHTML=off?'–':bad?'<b class="z2">sensor não responde</b>':sep(zona(t,[TEMP_ATENC,TEMP_ALTO],['normal','quente','muito quente']),trend('temperature_c'));
  $('gHs').innerHTML=off?'–':bad?'<b class="z2">sensor não responde</b>':sep(zona(h,[40,80],['ar seco','moderada','ar úmido']),trend('relative_humidity'));
  $('gRs').innerHTML=off?'–':sep(zona(r,[0.05,lim],['sem chuva','chovendo','chuva forte']),trend('rainfall_mm'));
  $('gIs').innerHTML=off||ix==null?'–':zona(ix,[40,70],['pouco favorável','favorável','muito favorável']);
}

// ---------- gráficos ao vivo (ECharts) ----------
let periodoMin=60,seguir=true;
function pontos(vals){   // [[ms, valor]], com buraco onde a placa ficou parada (não inventa medição)
  const gap=ivNow()*3+10,out=[];   // pontos antigos vêm resumidos em blocos (span_s): o buraco só conta acima do bloco
  hist.forEach((h,i)=>{if(i&&tOf(h)-tOf(hist[i-1])>Math.max(gap,2*Math.max(h.span_s||0,hist[i-1].span_s||0)+10))out.push([(tOf(hist[i-1])+1)*1000,null]);out.push([tOf(h)*1000,vals[i]])});return out}
function faixas(lista){return lista.map(([a,b,nome,cor])=>[{name:nome,yAxis:a,itemStyle:{color:cor},label:{color:css('--mut'),position:'insideTopRight',fontSize:10}},{yAxis:b}])}
const AMAR='rgba(224,161,0,.11)',VERM='rgba(217,48,37,.10)',VERD='rgba(31,157,85,.07)';
function opcao(dados,cor,unit,dec,ymin,ymax,bands,extra={}){
  const ult=dados.filter(p=>p[1]!=null).slice(-1);
  const fim=hist.length?tOf(last())*1000:Date.now(),ini=periodoMin?fim-periodoMin*60000:null;
  return {animationDurationUpdate:500,
    grid:{left:46,right:18,top:12,bottom:26},
    tooltip:{trigger:'axis',confine:true,axisPointer:{type:'line'},
      formatter:ps=>{const p=ps.find(x=>x.seriesType!='effectScatter')||ps[0];return`<b>${quando(p.value[0]/1000)}</b><br>${p.value[1]==null?'sem leitura':nf(p.value[1],dec)+unit}`}},
    xAxis:{type:'time',axisLabel:{color:css('--mut'),hideOverlap:true,formatter:{year:'{yyyy}',month:'{MM}/{yyyy}',day:'{dd}/{MM}',hour:'{HH}:{mm}',minute:'{HH}:{mm}',second:'{HH}:{mm}:{ss}',millisecond:'{HH}:{mm}:{ss}'}},axisLine:{lineStyle:{color:css('--line')}},splitLine:{show:false}},
    yAxis:{type:'value',min:ymin,max:ymax,axisLabel:{color:css('--mut'),formatter:v=>nf(v,dec)},splitLine:{lineStyle:{color:css('--line')}}},
    dataZoom:[{type:'inside',filterMode:'none',...(seguir?{startValue:ini??undefined,endValue:fim,start:ini?undefined:0,end:ini?undefined:100}:{})}],
    series:[{type:'line',data:dados,showSymbol:false,connectNulls:false,lineStyle:{width:2.4,color:cor},itemStyle:{color:cor},
        areaStyle:{color:new echarts.graphic.LinearGradient(0,0,0,1,[{offset:0,color:cor+'55'},{offset:1,color:cor+'05'}])},
        markArea:{silent:true,data:faixas(bands)},...extra},
      {type:'effectScatter',data:ult,symbolSize:9,rippleEffect:{scale:3,brushType:'stroke'},itemStyle:{color:cor},z:5,tooltip:{show:false}}]};
}
function showCharts(){
  if(!window.echarts)return;
  const T=hist.map(h=>h.temperature_c),H=hist.map(h=>h.relative_humidity),R=hist.map(h=>h.rainfall_mm??0);
  const c1h=chuvaJanela(),I=hist.map((h,i)=>idxClima(h.temperature_c,h.relative_humidity,c1h[i]));
  const lim=rainLim();
  ec('cI').setOption(opcao(pontos(I),'#7a3fb0','',0,0,100,
    [[0,40,'pouco favorável',VERD],[40,70,'favorável',AMAR],[70,100,'muito favorável',VERM]]),true);
  ec('cT').setOption(opcao(pontos(T),'#e07a12',' °C',1,v=>Math.floor(v.min-1),v=>Math.ceil(Math.max(v.max+1,TEMP_ATENC+1)),
    [[TEMP_ATENC,TEMP_ALTO,'quente',AMAR],[TEMP_ALTO,60,'muito quente',VERM]]),true);
  ec('cH').setOption(opcao(pontos(H),'#1f6fb2',' %',0,v=>Math.max(0,Math.floor(v.min-5)),v=>Math.min(100,Math.ceil(v.max+5)),
    [[0,40,'ar seco',VERD],[40,80,'moderada',AMAR],[80,100,'ar úmido',VERM]]),true);
  ec('cR').setOption(opcao(pontos(R),'#16968a',' mm',1,0,v=>Math.max(Math.ceil(v.max*1.15),Math.ceil(lim*1.4)),
    [[lim,1e6,'chuva forte',VERM]],
    {step:'end',markLine:{silent:true,symbol:'none',lineStyle:{color:css('--bad'),type:'dashed'},label:{formatter:`limite ${nf(lim)} mm`,color:css('--bad'),position:'insideEndTop'},data:[{yAxis:lim}]}}),true);
  ['cI','cT','cH','cR'].forEach(id=>{const c=EC[id];if(!c.__z){c.__z=1;c.on('datazoom',e=>{if(!e.batch&&!e.__prog)seguir=false;marcaPeriodo()})}});
}
function marcaPeriodo(){document.querySelectorAll('.periodo button').forEach(b=>b.classList.toggle('sel',seguir&&+b.dataset.min===periodoMin))}
document.querySelectorAll('.periodo button').forEach(b=>b.onclick=()=>{periodoMin=+b.dataset.min;seguir=true;marcaPeriodo();showCharts()});
function baixarCsv(e){e.preventDefault();if(cur)location.href='/api/export.csv?station='+encodeURIComponent(cur);else toast('Nenhuma estação ainda.')}
// ---------- modo apresentação ----------
function toggleApres(){const on=document.body.classList.toggle('apres');$('ap').textContent=on?'Sair da apresentação':'Modo apresentação';
  try{on?document.documentElement.requestFullscreen?.().catch(()=>{}):document.fullscreenElement&&document.exitFullscreen()}catch(_){}
  setTimeout(()=>Object.values(EC).forEach(c=>c.resize()),350)}
addEventListener('keydown',e=>{if(e.key=='Escape'&&document.body.classList.contains('apres'))toggleApres()});

// ---------- saúde ----------
function showHealth(){
  const d=last(),s=d?.sensors||{},keys=Object.keys(s);
  $('parts').innerHTML=!d?'<li class="empty">Aguardando a primeira leitura…</li>':!keys.length
    ?'<li class="empty">A placa não informou o estado das peças (firmware antigo).</li>'
    :keys.map(k=>{const[ic,txt,cls]=STATE[s[k]]||['⚠️',s[k],'warn'];
      return `<li><span class="ic">${ic}</span><span class="nm">${esc(PART[k]||k)}<br><small>${esc(PART_DO[k]||'')}</small></span><span class="stt ${cls}">${esc(txt)}</span></li>`}).join('');
  $('fu').textContent=d?.uptime_s!=null&&!stale()?ago(d.uptime_s+now()-tOf(d)):'–';
  $('fl').textContent=d?'há '+ago(now()-tOf(d)):'–';
  $('fi').textContent=cfg.interval_s?cfg.interval_s+' s':'–';
  $('fr').textContent=nf(rainLim())+' mm';
  const la=latencia(),pe=perdas();
  $('fa').textContent=la==null?'–':la<0.5?'menos de 1 s':'≈ '+nf(la,1)+' s';
  $('fp').textContent=pe==null?'–':`${pe.perd} de ${pe.esp} (${nf(pe.perd/pe.esp*100,1)}%)`;
  showIp();
}
// atraso = hora que o servidor recebeu − hora que a placa mediu (relógio da placa acertado pela internet, NTP)
function latencia(){
  const r=hist.filter(h=>!h.span_s&&h.recv_ts).slice(-30).map(h=>h.recv_ts-(h.ts??h.timestamp)).filter(x=>x>=0&&x<600);
  return r.length<3?null:r.reduce((a,b)=>a+b,0)/r.length}
// perdas na última hora: pelo relógio interno da placa (uptime) dá para saber quantas leituras deveriam ter chegado
function perdas(){
  const r=hist.filter(h=>!h.span_s&&h.uptime_s!=null&&now()-tOf(h)<=3600);
  const dif=[];for(let i=1;i<r.length;i++){const d=r[i].uptime_s-r[i-1].uptime_s;if(d>0)dif.push(d)}
  if(dif.length<4)return null;
  const iv=[...dif].sort((a,b)=>a-b)[dif.length>>1];   // intervalo típico (mediana)
  let perd=0;dif.forEach(d=>{const f=Math.round(d/iv)-1;if(f>0&&f<=3)perd+=f});   // pausa maior = estação desativada, não perda
  return{perd,esp:r.length+perd}}
let ipServ=null;
function showIp(){const d=last(),pl=d&&!stale()?d.net:null;
  $('ip').className='pill '+(ipServ=='IPv6'&&(!pl||pl=='IPv6')?'ok':ipServ?'warn':'bad');
  $('ip').lastElementChild.textContent=ipServ=='IPv6'&&pl=='IPv6'?'IPv6':(ipServ?'Servidor '+ipServ:'sem broker')+(pl?' · Placa '+pl:'');
  $('ip').title='Versão de IP: servidor ↔ broker MQTT'+(pl?' e placa ↔ broker':'')}
function setStatus(s){status=s;const on=s=='online';$('st').className='pill '+(on?'ok':s=='offline'?'bad':'');
  $('st').lastElementChild.textContent=on?'online':s=='offline'?'offline':'sem status'}

// ---------- eventos em português ----------
function evText(e){
  const d=e.detail||'';let js=null;try{js=JSON.parse(d)}catch(_){}
  switch(e.kind){
    case'status':return d=='online'?['🔌','Estação conectou','ok']:['🔌','Estação desconectou','bad'];
    case'sensor_erro':{const[k,v]=d.split(': ');const nm=PART[k]||k;
      return v=='instavel'?['⚠️',`${nm}: leitura instável (mau contato)`,'warn']:['❌',`${nm} parou de responder`,'bad']}
    case'sensor_ok':{const k=d.split(': ')[0];return['✅',`${PART[k]||k} voltou a funcionar`,'ok']}
    case'alert':return['🚨','Alerta: '+d.split(',').map(x=>x=='chuva'?'chuva forte (acima do limite)':x=='calor'?'temperatura alta':x).join(' e '),'bad'];
    case'cmd':return['📤','Comando enviado: '+cmdText(js),''];
    case'ack':{const c=js&&(js.cfg||js);const at=c&&typeof c.ativo=='boolean'?(c.ativo?'estação ativada, ':'estação desativada, '):'';
      return['📥',c&&c.interval_s!=null?`Placa confirmou: ${at}lê a cada ${c.interval_s} s, limite de chuva ${nf(c.rain_alert_mm)} mm`:'Placa confirmou o comando','']}
    case'bad_payload':return['⚠️','Mensagem inválida recebida da placa','warn'];
    default:return['•',e.kind+' '+d,''];
  }
}
function cmdText(c){if(!c)return'?';const p=[];if(c.ativo!=null)p.push(c.ativo?'ativar a estação':'desativar a estação');if(c.restart)p.push('reiniciar a placa');if(c.interval_s!=null)p.push(`ler a cada ${c.interval_s} s`);
  if(c.rain_alert_mm!=null)p.push(`limite de chuva ${nf(c.rain_alert_mm)} mm`);if(c.led!=null)p.push(c.led?'ligar LED':'desligar LED');return p.join(', ')}
async function loadEvents(){
  const all=await j('/api/events?limit=150');
  const ack=all.find(e=>e.kind=='ack'&&e.station_id==cur);if(ack){try{const a=JSON.parse(ack.detail);learnCfg(a.cfg||a)}catch(_){}}
  const ev=all.filter(e=>!cur||e.station_id==cur).slice(0,40);
  $('ev').innerHTML=ev.length?ev.map(e=>{const[ic,txt,cls]=evText(e);return `<li><time>${hhmm(e.ts)}</time><span>${ic}</span><span class="${cls}">${esc(txt)}</span></li>`}).join(''):'<li class="empty">Nada ainda.</li>';
}
function learnCfg(c){if(!c)return;
  if(c.temp_alerta_c!=null)TEMP_ALTO=+c.temp_alerta_c;if(c.temp_atencao_c!=null)TEMP_ATENC=+c.temp_atencao_c;showLimites();if(typeof c.ativo=='boolean'){if(c.ativo!==cfg.ativo)ativoPend=0;cfg.ativo=c.ativo}if(c.interval_s)cfg.interval_s=+c.interval_s;if(c.rain_alert_mm!=null)cfg.rain_alert_mm=+c.rain_alert_mm;
  if(document.activeElement!==$('iv')&&cfg.interval_s)$('iv').value=cfg.interval_s;if(document.activeElement!==$('ra')&&cfg.rain_alert_mm!=null)$('ra').value=cfg.rain_alert_mm}

// ---------- comandos ----------
function toast(m){const t=$('toast');t.textContent=m;t.style.display='block';clearTimeout(toast.h);toast.h=setTimeout(()=>t.style.display='none',3500)}
async function cmd(b,label){if(!cur)return;try{await j('/api/cmd/'+encodeURIComponent(cur),{method:'POST',headers:{'content-type':'application/json'},body:JSON.stringify(b)});
  toast(`${label}: enviado. Esperando a placa confirmar…`);loadEvents()}catch(e){toast('Não foi possível enviar: '+e.message)}}
const sendIv=()=>cmd({interval_s:+$('iv').value},'Intervalo de '+$('iv').value+' s');
const sendRa=()=>cmd({rain_alert_mm:+$('ra').value},'Limite de chuva de '+$('ra').value+' mm');
function restart(){if(!cur||!confirm(`Reiniciar a placa "${cur}"?\nEla fica alguns segundos offline e volta com intervalo e limiar padrão (ativada ou desativada, como estava).`))return;
  cmd({restart:true},'Reiniciar');$('rb').disabled=true;setTimeout(()=>$('rb').disabled=false,8000)}

// ---------- dados ----------
function renderAll(){showRisk();showGauges();showCharts();showHealth()}
async function loadStations(){
  const s=await j('/api/stations'),sel=$('sel'),keep=sel.value;
  sel.innerHTML=s.length?s.map(x=>`<option value="${esc(x.station_id)}">Estação ${esc(x.station_id)}</option>`).join(''):'<option value="">nenhuma estação</option>';
  if(keep&&s.some(x=>x.station_id==keep))sel.value=keep;cur=sel.value||null;
  // com uma estação só não precisa escolher: mostra só o nome
  sel.hidden=s.length<2;$('one').textContent=s.length==1?'Estação '+s[0].station_id:s.length?'':'nenhuma estação';
  const x=s.find(y=>y.station_id==cur);setStatus(x?x.status:'unknown');await loadHist();
}
async function loadHist(){cfg={interval_s:null,rain_alert_mm:null,ativo:null};hist=cur?await j('/api/telemetry?station='+encodeURIComponent(cur)+'&hours='+HIST_H):[];await loadEvents();renderAll()}
$('sel').onchange=()=>{cur=$('sel').value;loadStations()};
function connect(){
  const ws=new WebSocket((location.protocol=='https:'?'wss://':'ws://')+location.host+'/ws');
  const set=(cls,t)=>{$('ws').className='pill '+cls;$('ws').lastElementChild.textContent=t};
  ws.onopen=()=>set('ok','ao vivo');
  ws.onclose=()=>{set('bad','reconectando');setTimeout(connect,2000)};
  ws.onmessage=ev=>{const m=JSON.parse(ev.data);
    if(m.type=='telemetry'){if(![...$('sel').options].some(o=>o.value==m.station_id)){loadStations();return}
      if(m.station_id!=cur)return;const p=last();hist.push(m);if(hist.length>40000)hist=hist.slice(-40000);if(status!='online')setStatus('online');renderAll();
      if(!p||JSON.stringify(p.sensors||{})!=JSON.stringify(m.sensors||{})||(m.alert&&m.alert.length))loadEvents()}
    else if(m.type=='status'){if(![...$('sel').options].some(o=>o.value==m.station_id)){loadStations();return}
      if(m.station_id==cur){setStatus(m.status);showAtivo()}loadEvents();if(m.status=='online'&&m.station_id==cur)toast(`Estação ${m.station_id} conectou`)}
    else if(m.type=='ack'){if(m.station_id==cur){try{const a=JSON.parse(m.data);learnCfg(a.cfg||a)}catch(_){}renderAll()}loadEvents()}};
}
async function loadHealth(){try{const h=await j('/api/health');ipServ=h.ip||(h.mqtt?'IP ?':null);showIp();
  const ch=(h.notify||[]).map(c=>c=='telegram'?'Telegram':c=='ntfy'?'app ntfy':'e-mail');
  $('nt').textContent=ch.length?`Ativo: ${ch.join(' e ')}. Avisa quando começa ou acaba o risco, uma peça quebra ou a estação cai.`
      +(h.ntfy_topic?` No celular: app "ntfy" → assinar o canal "${h.ntfy_topic}".`:'')+(h.notify_error?` Último erro: ${h.notify_error}`:'')
    :'Não configurado (falta NTFY_TOPIC ou o bot do Telegram no arquivo .env do servidor).'}
  catch(_){ipServ=null;$('ip').className='pill bad';$('ip').lastElementChild.textContent='servidor fora'}}
async function testNotify(){try{const r=await j('/api/notify/test',{method:'POST'});toast('Aviso de teste enviado por '+r.sent.join(' e ')+'. Confira o celular.')}
  catch(e){toast('Avisos não configurados ainda.')}}
loadStations();connect();loadHealth();
setInterval(()=>{showRisk();showHealth()},1000);setInterval(loadHealth,10000);setInterval(loadEvents,20000);
addEventListener('resize',()=>Object.values(EC).forEach(c=>c.resize()));

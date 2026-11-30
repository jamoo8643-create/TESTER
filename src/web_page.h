// Pocket Reader - the page your phone opens to send books to the Cardputer.
// EPUB and PDF files are converted to plain text on the phone, so the
// Cardputer only ever receives small text files.
#pragma once
#include <pgmspace.h>

static const char INDEX_HTML[] PROGMEM = R"HTML(<!doctype html>
<html lang="en"><head><meta charset="utf-8">
<meta name="viewport" content="width=device-width,initial-scale=1">
<title>Pocket Reader</title>
<style>
:root{--bg:#121216;--card:#1d1c24;--fg:#ece6d6;--dim:#8f8a99;--acc:#ff4840;--ok:#4fd18b}
@media (prefers-color-scheme:light){:root{--bg:#f4ecd8;--card:#fffaf0;--fg:#241e1a;--dim:#7d6f60;--acc:#c81e1e;--ok:#18864b}}
*{box-sizing:border-box}body{margin:0;background:var(--bg);color:var(--fg);font:16px/1.45 -apple-system,system-ui,sans-serif}
main{max-width:640px;margin:0 auto;padding:16px}
h1{font-size:22px;margin:4px 0 2px}h1 b{color:var(--acc)}h2{font-size:16px;margin:0 0 10px}
.sub{color:var(--dim);font-size:14px;margin-bottom:14px}
section{background:var(--card);border-radius:14px;padding:14px;margin:12px 0}
input,select,textarea,button{font:inherit;width:100%;border-radius:10px;border:1px solid #0000;padding:10px;margin:4px 0;background:var(--bg);color:var(--fg)}
textarea{min-height:110px}
button{background:var(--acc);color:#fff;font-weight:600;border:0}
button.ghost{background:transparent;color:var(--dim);border:1px solid var(--dim);width:auto;padding:4px 10px;font-size:13px;margin:0 0 0 6px}
.row{display:flex;gap:8px}.row>*{flex:1}
.stats{display:flex;gap:8px;text-align:center}.stats div{flex:1;background:var(--bg);border-radius:10px;padding:8px}
.stats b{display:block;font-size:20px}.stats span{font-size:12px;color:var(--dim)}
.bar{height:6px;background:var(--bg);border-radius:3px;margin-top:10px;overflow:hidden}.bar i{display:block;height:100%;background:var(--acc)}
#log{font-size:13px;color:var(--dim);white-space:pre-wrap;margin-top:6px}
.item{display:flex;align-items:center;padding:8px 0;border-top:1px solid #8882}
.item .t{flex:1;min-width:0}.item .t div{white-space:nowrap;overflow:hidden;text-overflow:ellipsis}
.item small{color:var(--dim)}.cat{color:var(--acc);font-size:12px;text-transform:uppercase;letter-spacing:.05em;margin-top:12px}
a{color:var(--acc)}
</style></head><body><main>
<h1>Pocket <b>Reader</b></h1>
<div class="sub">Send things to read to your Cardputer. Keep this page open while it works.</div>

<section><h2>Today</h2>
<div class="stats"><div><b id="sToday">-</b><span>words today</span></div><div><b id="sStreak">-</b><span>day streak</span></div><div><b id="sWpm">-</b><span>avg wpm</span></div></div>
<div class="bar"><i id="sBar" style="width:0"></i></div>
<div class="row" style="margin-top:8px"><input id="goal" type="number" min="100" step="100" placeholder="Daily goal (words)"><button onclick="setGoal()">Set goal</button></div>
</section>

<section><h2>Add books and documents</h2>
<div class="sub" style="margin:0">EPUB, PDF, TXT, Markdown or HTML. Kindle books with DRM can't be read.</div>
<select id="dir"><option value="books">Books</option><option value="short">Short reads</option><option value="phone">From my phone</option></select>
<input id="files" type="file" multiple accept=".epub,.pdf,.txt,.md,.htm,.html,text/plain,application/epub+zip,application/pdf">
<button onclick="sendFiles()">Send to Cardputer</button>
<div id="log"></div>
</section>

<section><h2>Save a web page</h2>
<input id="url" type="url" placeholder="https://...">
<button onclick="sendUrl()">Save article</button>
<div class="sub" style="margin:4px 0 0">The Cardputer downloads it and keeps just the text. Wikipedia links are saved as full articles.</div>
</section>

<section><h2>Paste text</h2>
<input id="ptitle" placeholder="Title">
<textarea id="ptext" placeholder="Paste anything here"></textarea>
<button onclick="sendPaste()">Send</button>
</section>

<section><h2>Library</h2><div id="lib">Loading...</div></section>

<section><h2>Highlights</h2><div id="hl" class="sub">Loading...</div><a href="/api/highlights" download="highlights.txt">Download all highlights</a></section>

<section><h2>Ask AI settings</h2>
<div class="sub" style="margin:0">Use Ollama on your PC (free, private) or Claude with an API key.</div>
<select id="aiProv" onchange="aiHint()"><option value="openai">Ollama / LM Studio on my PC</option><option value="anthropic">Claude (API key)</option></select>
<input id="aiUrl" placeholder="http://192.168.x.x:11434/v1/chat/completions">
<input id="aiModel" placeholder="Model, e.g. llama3.2">
<input id="aiKey" type="password" placeholder="API key (leave blank to keep the saved one)">
<button onclick="saveAi()">Save AI settings</button>
</section>
<div class="sub" style="text-align:center">Classic books are public domain, from Project Gutenberg.</div>
</main>
<script>
const $=id=>document.getElementById(id);
const log=m=>{$('log').textContent+=m+'\n'};
async function j(u,o){const r=await fetch(u,o);if(!r.ok)throw new Error(await r.text()||r.status);return r.json()}

function fold(s){
 return s.normalize('NFKD').replace(/[̀-ͯ]/g,'')
  .replace(/[‘’‚‛′´]/g,"'").replace(/[“”„″«»]/g,'"')
  .replace(/[‐-–−]/g,'-').replace(/[—―]/g,'--').replace(/…/g,'...')
  .replace(/[  -  ]/g,' ').replace(/Æ/g,'AE').replace(/æ/g,'ae').replace(/Œ/g,'OE')
  .replace(/œ/g,'oe').replace(/ß/g,'ss').replace(/[•●]/g,'*').replace(/[^\x20-\x7E\n]/g,'')}
const clean=s=>fold(s||'').replace(/\s+/g,' ').trim();
function slug(s){return (clean(s).toLowerCase().replace(/[^a-z0-9]+/g,'-').replace(/^-|-$/g,'')||'untitled').slice(0,40)}

function htmlToLines(html,out){
 const doc=new DOMParser().parseFromString(html,'text/html');
 const BLOCK=/^(p|li|blockquote|pre|h4|h5|h6|dd|dt|figcaption|td|th|caption)$/;
 const walk=el=>{for(const n of el.children){const t=n.tagName.toLowerCase();
  if(/^(script|style|nav|head|svg|math)$/.test(t))continue;
  if(/^h[1-3]$/.test(t)){const s=clean(n.textContent);if(s)out.push('# '+s)}
  else if(BLOCK.test(t)||!n.children.length){const s=clean(n.textContent);if(s)out.push(s)}
  else walk(n)}};
 if(doc.body)walk(doc.body);return out}

async function unzip(buf){
 const dv=new DataView(buf);let e=-1;
 for(let i=buf.byteLength-22;i>=Math.max(0,buf.byteLength-65557);i--)if(dv.getUint32(i,true)===0x06054b50){e=i;break}
 if(e<0)throw new Error('not a zip/epub file');
 const n=dv.getUint16(e+10,true);let o=dv.getUint32(e+16,true);const files={};
 for(let k=0;k<n;k++){const m=dv.getUint16(o+10,true),cs=dv.getUint32(o+20,true),nl=dv.getUint16(o+28,true),xl=dv.getUint16(o+30,true),cl=dv.getUint16(o+32,true),lh=dv.getUint32(o+42,true);
  files[new TextDecoder().decode(new Uint8Array(buf,o+46,nl))]={m,cs,lh};o+=46+nl+xl+cl}
 return async name=>{const f=files[name];if(!f)return null;const ln=dv.getUint16(f.lh+26,true),lx=dv.getUint16(f.lh+28,true);
  const d=new Uint8Array(buf,f.lh+30+ln+lx,f.cs);if(f.m===0)return new TextDecoder().decode(d);
  const s=new Blob([d]).stream().pipeThrough(new DecompressionStream('deflate-raw'));return new TextDecoder().decode(await new Response(s).arrayBuffer())}}

function joinPath(base,href){const parts=(base+decodeURIComponent(href.split('#')[0])).split('/');const out=[];
 for(const p of parts){if(p==='..')out.pop();else if(p!=='.'&&p!=='')out.push(p)}return out.join('/')}

async function epubToText(file){
 const read=await unzip(await file.arrayBuffer());
 const cont=new DOMParser().parseFromString(await read('META-INF/container.xml'),'application/xml');
 const opfPath=cont.getElementsByTagName('rootfile')[0].getAttribute('full-path');
 const opf=new DOMParser().parseFromString(await read(opfPath),'application/xml');
 const DC='http://purl.org/dc/elements/1.1/';
 const title=clean((opf.getElementsByTagNameNS(DC,'title')[0]||{}).textContent||file.name.replace(/\.epub$/i,''));
 const author=clean((opf.getElementsByTagNameNS(DC,'creator')[0]||{}).textContent||'');
 const base=opfPath.includes('/')?opfPath.slice(0,opfPath.lastIndexOf('/')+1):'';
 const man={};for(const it of opf.getElementsByTagName('item'))man[it.getAttribute('id')]=it.getAttribute('href');
 const lines=['# '+title];if(author)lines.push('by '+author);
 const spine=[...opf.getElementsByTagName('itemref')];let i=0;
 for(const ref of spine){const h=man[ref.getAttribute('idref')];i++;if(!h)continue;
  const x=await read(joinPath(base,h));if(x)htmlToLines(x,lines);if(i%10===0)log('  '+i+'/'+spine.length+' sections')}
 return {title,text:lines.join('\n')+'\n'}}

function loadScript(src){return new Promise((ok,bad)=>{const s=document.createElement('script');s.src=src;s.onload=ok;s.onerror=()=>bad(new Error('needs internet to read PDFs'));document.head.appendChild(s)})}
async function pdfToText(file){
 if(!window.pdfjsLib){await loadScript('https://cdnjs.cloudflare.com/ajax/libs/pdf.js/3.11.174/pdf.min.js');
  pdfjsLib.GlobalWorkerOptions.workerSrc='https://cdnjs.cloudflare.com/ajax/libs/pdf.js/3.11.174/pdf.worker.min.js'}
 const pdf=await pdfjsLib.getDocument({data:await file.arrayBuffer()}).promise;
 const title=clean(file.name.replace(/\.pdf$/i,''));const paras=['# '+title];let cur='';
 for(let p=1;p<=pdf.numPages;p++){const tc=await (await pdf.getPage(p)).getTextContent();let line='';const lines=[];
  for(const it of tc.items){line+=it.str;if(it.hasEOL){lines.push(line);line=''}}if(line)lines.push(line);
  const avg=lines.reduce((a,l)=>a+l.length,0)/Math.max(1,lines.length);
  for(const l0 of lines){const l=clean(l0);if(!l){if(cur)paras.push(cur);cur='';continue}
   if(/^\d+$/.test(l))continue;cur=cur?(cur.endsWith('-')?cur.slice(0,-1)+l:cur+' '+l):l;
   if(/[.!?:"']$/.test(l)&&l.length<avg*0.85){paras.push(cur);cur=''}}
  if(p%10===0)log('  page '+p+'/'+pdf.numPages)}
 if(cur)paras.push(cur);return {title,text:paras.join('\n')+'\n'}}

async function toText(file){
 const n=file.name.toLowerCase();
 if(n.endsWith('.epub'))return epubToText(file);
 if(n.endsWith('.pdf'))return pdfToText(file);
 const raw=await file.text();const title=clean(file.name.replace(/\.[^.]+$/,''));
 if(n.endsWith('.html')||n.endsWith('.htm'))return {title,text:htmlToLines(raw,['# '+title]).join('\n')+'\n'};
 let t=fold(raw.replace(/\r/g,''));
 if(!t.startsWith('# '))t='# '+title+'\n'+t;
 return {title,text:t}}

async function upload(title,text,dir){
 const fd=new FormData();fd.append('file',new Blob([text],{type:'text/plain'}),slug(title)+'.txt');
 const r=await fetch('/api/upload?dir='+dir,{method:'POST',body:fd});if(!r.ok)throw new Error(await r.text())}

async function sendFiles(){
 const fs=[...$('files').files];if(!fs.length)return alert('Pick a file first');$('log').textContent='';
 for(const f of fs){try{log('Converting '+f.name+'...');const {title,text}=await toText(f);
  log('Sending "'+title+'" ('+Math.round(text.length/1024)+' KB)...');await upload(title,text,$('dir').value);log('Done: '+title)}
  catch(e){log('Failed: '+f.name+' - '+e.message)}}
 $('files').value='';refresh()}

async function sendUrl(){const u=$('url').value.trim();if(!u)return;$('log').textContent='';
 try{const r=await j('/api/url?url='+encodeURIComponent(u),{method:'POST'});alert('Saved: '+r.title);$('url').value='';refresh()}
 catch(e){alert('Could not save it: '+e.message)}}

async function sendPaste(){const t=$('ptitle').value.trim()||'Pasted text',x=$('ptext').value;if(!x.trim())return;
 try{await upload(t,'# '+clean(t)+'\n'+fold(x.replace(/\r/g,''))+'\n','phone');$('ptext').value='';$('ptitle').value='';alert('Sent');refresh()}
 catch(e){alert('Failed: '+e.message)}}

async function del(p,t){if(!confirm('Delete "'+t+'"?'))return;await fetch('/api/delete?path='+encodeURIComponent(p),{method:'POST'});refresh()}
async function setGoal(){const g=+$('goal').value;if(g>=100){await fetch('/api/goal?words='+g,{method:'POST'});refresh()}}

async function saveAi(){const q=new URLSearchParams({provider:$('aiProv').value,url:$('aiUrl').value,model:$('aiModel').value,key:$('aiKey').value});
 try{await j('/api/ai?'+q,{method:'POST'});$('aiKey').value='';alert('Saved')}catch(e){alert('Failed: '+e.message)}}
function aiHint(){const a=$('aiProv').value==='anthropic';$('aiUrl').style.display=a?'none':'';$('aiModel').placeholder=a?'Model (blank = claude-opus-5-5)':'Model, e.g. llama3.2'}

const NAMES={books:'Books',short:'Short reads',phone:'From your phone',wiki:'Wikipedia',web:'Web pages',ai:'AI answers'};
function esc(s){return s.replace(/[&<>"']/g,c=>'&#'+c.charCodeAt(0)+';')}
async function refresh(){
 try{const s=await j('/api/stats');$('sToday').textContent=s.today;$('sStreak').textContent=s.streak;$('sWpm').textContent=s.wpm||'-';
  $('sBar').style.width=Math.min(100,100*s.today/s.goal)+'%';$('goal').placeholder='Daily goal: '+s.goal+' words';
  $('aiProv').value=s.ai_provider==='anthropic'?'anthropic':'openai';$('aiUrl').value=s.ai_url||'';$('aiModel').value=s.ai_model||'';aiHint()}catch(e){}
 try{const l=await j('/api/list');let h='',last='';
  for(const d of l){if(d.cat!==last){h+='<div class="cat">'+NAMES[d.cat]+'</div>';last=d.cat}
   h+='<div class="item"><div class="t"><div>'+esc(d.title)+'</div><small>'+Math.round(d.size/1024)+' KB'+(d.pct?' &middot; '+d.pct+'% read':'')+'</small></div>'+
   '<a href="/api/file?path='+encodeURIComponent(d.path)+'" download><button class="ghost">Save</button></a>'+
   '<button class="ghost" data-p="'+esc(d.path)+'" data-t="'+esc(d.title)+'" onclick="del(this.dataset.p,this.dataset.t)">Delete</button></div>'}
  $('lib').innerHTML=h||'Nothing yet.'}catch(e){$('lib').textContent='Could not load the library.'}
 try{const t=await (await fetch('/api/highlights')).text();const rows=t.trim().split('\n').filter(Boolean).slice(-8).reverse();
  $('hl').innerHTML=rows.length?rows.map(r=>{const p=r.split('\t');return '<p>&ldquo;'+esc(p[3]||'')+'&rdquo;<br><small>'+esc(p[0]||'')+'</small></p>'}).join(''):'None yet. Press m while reading to save one.'}catch(e){}}
refresh();
</script></body></html>)HTML";

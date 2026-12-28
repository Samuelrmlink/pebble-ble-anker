// Self-contained data:text/html settings page for Pebble SOLIX C1000.
// Supports Local P-256 Key Generation, Private Key / JSON Import,
// and JSON Export compatible with bluetooth_rp2_webapp (btgw-anker-key-v1 / anker.json).

function esc(s) {
  return String(s == null ? '' : s).replace(/[&<>"]/g, function (c) {
    return { '&': '&amp;', '<': '&lt;', '>': '&gt;', '"': '&quot;' }[c];
  });
}

module.exports = function (cfg) {
  var modeNames = ['Not Configured', 'Imported Key', 'Local Guest'];
  var modeLabel = modeNames[cfg.keyMode] || 'Not Configured';
  var fp = cfg.pubHex && cfg.pubHex.length >= 128
    ? (cfg.pubHex.substr(0, 4) + ':' + cfg.pubHex.substr(124, 4)).toUpperCase()
    : '--';

  var html =
    '<!doctype html><html><head><meta charset="utf-8">' +
    '<meta name="viewport" content="width=device-width,initial-scale=1">' +
    '<title>SOLIX C1000 Settings</title><style>' +
    '*{box-sizing:border-box}' +
    'body{font:15px -apple-system,Roboto,sans-serif;margin:0;padding:16px;background:#f4f5f7;color:#111}' +
    'h1{font-size:21px;margin:0 0 4px}h2{font-size:15px;margin:18px 0 8px;border-bottom:1px solid #d8dce2;padding-bottom:4px}' +
    'p.sub{color:#555;margin:0 0 12px;font-size:13px}' +
    '.card{background:#fff;border:1px solid #d8dce2;border-radius:10px;padding:12px;margin-bottom:12px}' +
    '.badge{display:inline-block;padding:2px 8px;border-radius:99px;font-size:12px;font-weight:600;background:#e6f4ea;color:#137333}' +
    'label{display:block;font-weight:600;font-size:13px;margin:10px 0 4px}' +
    'input,select,textarea{width:100%;padding:10px;font-size:14px;border:1px solid #c6cbd2;border-radius:8px;background:#fff;color:#111;font-family:inherit}' +
    'textarea{font-family:ui-monospace,Menlo,monospace;font-size:12px;min-height:76px}' +
    'input.mono{font-family:ui-monospace,Menlo,monospace;font-size:13px}' +
    '.row{display:flex;gap:8px;margin-top:10px}.row button{flex:1}' +
    'button{padding:11px 12px;font-size:14px;font-weight:600;border:0;border-radius:8px;cursor:pointer;background:#e5e7eb;color:#111}' +
    'button.pri{background:#1d4ed8;color:#fff;width:100%;margin-top:14px;padding:13px;font-size:16px}' +
    'button.ok{background:#15803d;color:#fff}button.warn{background:#b45309;color:#fff}' +
    '.chk{display:flex;align-items:center;gap:8px;margin-top:10px}.chk input{width:auto}' +
    '#msg{margin-top:10px;font-size:13px;font-weight:600;min-height:18px;color:#15803d}' +
    '#msg.err{color:#dc2626}' +
    '@media (prefers-color-scheme:dark){body{background:#111318;color:#f3f4f6}p.sub{color:#9ca3af}' +
    '.card{background:#1c1f26;border-color:#2e3340}h2{border-color:#2e3340}' +
    'input,select,textarea{background:#111318;color:#f3f4f6;border-color:#3a4050}' +
    'button{background:#2d3340;color:#f3f4f6}.badge{background:#14532d;color:#86efac}}' +
    '</style></head><body>' +
    '<h1>SOLIX C1000</h1>' +
    '<p class="sub">Direct BLE Central ECDH client for PebbleOS (wristla/ble-central).</p>' +

    '<div class="card">' +
    '<div>Active Key: <span class="badge" id="modeBadge">' + esc(modeLabel) + '</span> ' +
    '<span style="font-family:monospace;font-size:12px;opacity:.8">Pub ' + esc(fp) + '</span></div>' +
    '<div class="row">' +
    '<button type="button" class="ok" id="btnGen">Generate Local Key</button>' +
    '<button type="button" class="warn" id="btnClear">Clear Saved Keys</button>' +
    '</div>' +
    '<div id="msg"></div>' +
    '</div>' +

    '<div class="card">' +
    '<h2>Credentials &amp; Key Import</h2>' +
    '<label for="userId">Anker User ID / Guest UUID</label>' +
    '<input id="userId" class="mono" placeholder="40-hex cloud user_id or UUIDv4" value="' + esc(cfg.userId) + '">' +
    '<label for="privHex">P-256 Private Key (64 hex chars)</label>' +
    '<input id="privHex" class="mono" placeholder="Leave unchanged or paste 64 hex chars" value="' + esc(cfg.privHex) + '">' +
    '<label for="importJson">Import / Export JSON (anker.json or btgw-anker-key-v1)</label>' +
    '<textarea id="importJson" placeholder=\'{"user_id":"...","private_key":"...","mac":"AA:BB:CC:DD:EE:FF"}\'></textarea>' +
    '<div class="row">' +
    '<button type="button" id="btnImport">Parse JSON Above</button>' +
    '<button type="button" id="btnExport">Export Current JSON</button>' +
    '</div>' +
    '</div>' +

    '<div class="card">' +
    '<h2>Device &amp; Polling</h2>' +
    '<label for="targetMac">Target C1000 BLE MAC (blank = auto-scan)</label>' +
    '<input id="targetMac" class="mono" placeholder="AA:BB:CC:DD:EE:FF" value="' + esc(cfg.targetMac) + '">' +
    '<label for="pollSec">Full Status Poll Interval (seconds, 2–60)</label>' +
    '<input id="pollSec" type="number" min="2" max="60" value="' + esc(cfg.pollSec) + '">' +
    '<label for="tempUnit">Temperature Unit</label>' +
    '<select id="tempUnit">' +
    '<option value="0"' + (cfg.tempUnit === 0 ? ' selected' : '') + '>Follow C1000 Setting</option>' +
    '<option value="1"' + (cfg.tempUnit === 1 ? ' selected' : '') + '>Celsius (°C)</option>' +
    '<option value="2"' + (cfg.tempUnit === 2 ? ' selected' : '') + '>Fahrenheit (°F)</option>' +
    '</select>' +
    '<label class="chk"><input type="checkbox" id="autoConn"' + (cfg.autoConnect ? ' checked' : '') + '> Auto-connect on app launch</label>' +
    '</div>' +

    '<button class="pri" id="btnSave">Save &amp; Sync to Watch</button>' +

    '<script>' +
    'var curMode=' + Number(cfg.keyMode || 0) + ';' +
    'var action="save";' +
    'function $(id){return document.getElementById(id);}' +
    'function note(t,err){var m=$("msg");m.textContent=t;m.className=err?"err":"";}' +
    'function randHex(n){var a=new Uint8Array(n);if(window.crypto&&crypto.getRandomValues){crypto.getRandomValues(a);}else{for(var i=0;i<n;i++)a[i]=Math.floor(Math.random()*256);}return a;}' +
    'function hexStr(a){var s="";for(var i=0;i<a.length;i++){var h=a[i].toString(16);s+=h.length<2?"0"+h:h;}return s;}' +
    '$("btnGen").onclick=function(){' +
    '  var k=randHex(32);k[0]&=0x7f;k[31]|=1;' +
    '  var u=randHex(16);u[6]=(u[6]&0x0f)|0x40;u[8]=(u[8]&0x3f)|0x80;var uh=hexStr(u);' +
    '  var uuid=uh.slice(0,8)+"-"+uh.slice(8,12)+"-"+uh.slice(12,16)+"-"+uh.slice(16,20)+"-"+uh.slice(20,32);' +
    '  $("privHex").value=hexStr(k);$("userId").value=uuid;curMode=2;action="save";' +
    '  $("modeBadge").textContent="Local Guest (unsaved)";' +
    '  note("Generated fresh P-256 key + guest UUID. Tap Save to sync (press C1000 button on next connect).",false);' +
    '};' +
    '$("btnClear").onclick=function(){' +
    '  action="clear_keys";' +
    '  var out={action:"clear_keys",targetMac:$("targetMac").value.trim(),pollSec:Number($("pollSec").value)||5,tempUnit:Number($("tempUnit").value)||0,autoConnect:$("autoConn").checked,tzOffsetSec:-(new Date().getTimezoneOffset()*60)};' +
    '  location.href="pebblejs://close#"+encodeURIComponent(JSON.stringify(out));' +
    '};' +
    '$("btnImport").onclick=function(){' +
    '  try{' +
    '    var j=JSON.parse($("importJson").value);' +
    '    if(j.private_key)$("privHex").value=String(j.private_key).trim().toLowerCase();' +
    '    if(j.user_id)$("userId").value=String(j.user_id).trim();' +
    '    if(j.mac||j.target)$("targetMac").value=String(j.mac||j.target).trim().toUpperCase();' +
    '    curMode=j.guest?2:1;' +
    '    $("modeBadge").textContent=(curMode===2?"Local Guest":"Imported Key")+" (unsaved)";' +
    '    note("Imported fields from JSON. Tap Save & Sync to Watch.",false);' +
    '  }catch(e){note("Invalid JSON: "+e.message,true);}' +
    '};' +
    '$("btnExport").onclick=function(){' +
    '  var obj={format:"btgw-anker-key-v1",mac:$("targetMac").value.trim().toUpperCase(),product_code:"A1761",model:"SOLIX C1000(X)",user_id:$("userId").value.trim(),private_key:$("privHex").value.trim().toLowerCase(),guest:(curMode===2)};' +
    '  $("importJson").value=JSON.stringify(obj,null,2);' +
    '  note("Exported current credentials to text box above.",false);' +
    '};' +
    '$("btnSave").onclick=function(){' +
    '  var pk=$("privHex").value.trim().toLowerCase();' +
    '  if(pk&&!/^[0-9a-f]{64}$/.test(pk)){note("Private key must be 64 hex characters (or blank to keep current).",true);return;}' +
    '  var out={action:"save",userId:$("userId").value.trim(),privHex:pk,keyMode:pk?(curMode===0?1:curMode):curMode,targetMac:$("targetMac").value.trim().toUpperCase(),pollSec:Math.max(2,Math.min(60,Number($("pollSec").value)||5)),tempUnit:Number($("tempUnit").value)||0,autoConnect:$("autoConn").checked,tzOffsetSec:-(new Date().getTimezoneOffset()*60)};' +
    '  location.href="pebblejs://close#"+encodeURIComponent(JSON.stringify(out));' +
    '};' +
    '</script></body></html>';

  return 'data:text/html;charset=utf-8,' + encodeURIComponent(html);
};

var p256 = require('./p256');
var buildSettingsUrl = require('./settings');

var STORAGE_KEY = 'solix_c1000_cfg_v1';

// Clean defaults — zero credentials baked in; keys are imported via settings
// or generated locally on-watch / in the settings page.
var DEFAULTS = {
  keyMode: 0, // 0 = Not Configured, 1 = Imported, 2 = Local Guest
  userId: '',
  privHex: '',
  pubHex: '',
  targetMac: '',
  pollSec: 5,
  tempUnit: 0,
  autoConnect: true,
  tzOffsetSec: 0
};

function loadCfg() {
  var cfg = {};
  var k;
  for (k in DEFAULTS) cfg[k] = DEFAULTS[k];
  try {
    var raw = localStorage.getItem(STORAGE_KEY);
    if (raw) {
      var parsed = JSON.parse(raw);
      for (k in parsed) {
        if (parsed[k] !== undefined) cfg[k] = parsed[k];
      }
    }
  } catch (e) {
    console.log('SOLIX loadCfg error: ' + e);
  }
  return cfg;
}

function saveCfg(cfg) {
  try {
    localStorage.setItem(STORAGE_KEY, JSON.stringify(cfg));
  } catch (e) {
    console.log('SOLIX saveCfg error: ' + e);
  }
}

function sendDict(dict) {
  Pebble.sendAppMessage(
    dict,
    function () { console.log('SOLIX synced to watch'); },
    function (err) { console.log('SOLIX AppMessage err: ' + JSON.stringify(err)); }
  );
}

Pebble.addEventListener('ready', function () {
  console.log('SOLIX C1000 PKJS ready');
  sendDict({ CMD: 'req_state' });
});

Pebble.addEventListener('appmessage', function (e) {
  var p = e && e.payload ? e.payload : {};
  if (p.CMD === 'state') {
    var cfg = loadCfg();
    if (p.PUB_HEX !== undefined) {
      if (p.PUB_HEX !== cfg.pubHex) {
        // Watch generated a local key on-device or cleared credentials; drop stale privHex
        cfg.pubHex = p.PUB_HEX;
        cfg.privHex = '';
      }
    }
    if (p.USER_ID !== undefined) cfg.userId = p.USER_ID;
    if (p.TARGET_MAC !== undefined) cfg.targetMac = p.TARGET_MAC;
    if (p.POLL_SEC !== undefined) cfg.pollSec = Number(p.POLL_SEC) || 5;
    if (p.TZ_OFFSET !== undefined) cfg.tzOffsetSec = Number(p.TZ_OFFSET) || 0;
    if (p.KEY_MODE !== undefined) cfg.keyMode = Number(p.KEY_MODE) || 0;
    if (p.AUTO_CONNECT !== undefined) cfg.autoConnect = !!p.AUTO_CONNECT;
    if (p.TEMP_UNIT !== undefined) cfg.tempUnit = Number(p.TEMP_UNIT) || 0;
    saveCfg(cfg);
  }
});

Pebble.addEventListener('showConfiguration', function () {
  var cfg = loadCfg();
  Pebble.openURL(buildSettingsUrl(cfg));
});

Pebble.addEventListener('webviewclosed', function (e) {
  if (!e || !e.response || e.response === 'CANCELLED') {
    return;
  }
  var res;
  try {
    res = JSON.parse(decodeURIComponent(e.response));
  } catch (err) {
    console.log('SOLIX settings decode error: ' + err);
    return;
  }

  var cfg = loadCfg();

  if (res.action === 'clear_keys') {
    cfg.keyMode = 0;
    cfg.userId = '';
    cfg.privHex = '';
    cfg.pubHex = '';
    if (res.targetMac !== undefined) cfg.targetMac = res.targetMac;
    if (res.pollSec !== undefined) cfg.pollSec = res.pollSec;
    if (res.tempUnit !== undefined) cfg.tempUnit = res.tempUnit;
    if (res.autoConnect !== undefined) cfg.autoConnect = !!res.autoConnect;
    if (res.tzOffsetSec !== undefined) cfg.tzOffsetSec = res.tzOffsetSec;
    saveCfg(cfg);
    sendDict({
      CMD: 'clear_keys',
      TARGET_MAC: cfg.targetMac,
      POLL_SEC: cfg.pollSec,
      TZ_OFFSET: cfg.tzOffsetSec,
      AUTO_CONNECT: cfg.autoConnect ? 1 : 0,
      TEMP_UNIT: cfg.tempUnit
    });
    return;
  }

  var dict = { CMD: 'config' };

  if (res.privHex && res.privHex.length === 64) {
    if (!p256.isValidPrivateKeyHex(res.privHex)) {
      console.log('SOLIX invalid P-256 private key rejected');
      return;
    }
    var derivedPub = p256.privateKeyToPublicXYHex(res.privHex);
    cfg.privHex = res.privHex.toLowerCase();
    cfg.pubHex = derivedPub;
    cfg.keyMode = Number(res.keyMode || 1);
    dict.PRIV_HEX = cfg.privHex;
    dict.PUB_HEX = cfg.pubHex;
    dict.KEY_MODE = cfg.keyMode;
  }

  if (res.userId !== undefined) {
    cfg.userId = String(res.userId);
    dict.USER_ID = cfg.userId;
  }
  if (res.targetMac !== undefined) {
    cfg.targetMac = String(res.targetMac).toUpperCase();
    dict.TARGET_MAC = cfg.targetMac;
  }
  if (res.pollSec !== undefined) {
    cfg.pollSec = Math.max(2, Math.min(60, Number(res.pollSec) || 5));
    dict.POLL_SEC = cfg.pollSec;
  }
  if (res.tzOffsetSec !== undefined) {
    cfg.tzOffsetSec = Number(res.tzOffsetSec) || 0;
    dict.TZ_OFFSET = cfg.tzOffsetSec;
  }
  if (res.autoConnect !== undefined) {
    cfg.autoConnect = !!res.autoConnect;
    dict.AUTO_CONNECT = cfg.autoConnect ? 1 : 0;
  }
  if (res.tempUnit !== undefined) {
    cfg.tempUnit = Number(res.tempUnit) || 0;
    dict.TEMP_UNIT = cfg.tempUnit;
  }

  saveCfg(cfg);
  sendDict(dict);
});

/* Page for the browser build: loads bosconian.wasm, keeps the user's disk image in IndexedDB, runs the frame loop, input and sound.
   The engine side is src/web/main.c (bos_start, bos_frame, bos_audio_mix, ...). No libraries. */
(function () {
  'use strict';
  var BUILD = '__BUILD__';
  var W = 256, H = 208;                                   /* picture size, bos_fb() */
  var TI_UP = 1, TI_DOWN = 2, TI_LEFT = 4, TI_RIGHT = 8, TI_PAUSE = 0x10, TI_FIRE = 0x60, TI_EGG = 0x80;   /* src/title.h */
  var AUDIO_RATE = 44100, AUDIO_BUF = 2048, MIX_BLOCK = 1024;
  /* The disk images the engine was written against (see README). Anything else that parses as a disk is tried anyway. */
  var KNOWN = [
    { name: 'Bosconian (Dempa, 1988) [a3]', size: 1261824, crc: 0xECE528AC },
    { name: 'Bosconian (Dempa, 1988) [a3], raw 2HD image of the same disk', size: 1261568, crc: 0x7F0A8638 }
  ];
  var HI_KEY = 'bosconian.hiscore';

  function $(id) { return document.getElementById(id); }
  var logEl = $('log'), t0 = Date.now();
  function L(m) {
    var s = '[' + ((Date.now() - t0) / 1000).toFixed(2) + 's] ' + m + '\n';
    try { console.log(m); } catch (e) {}
    if (logEl) { logEl.textContent += s; if (logEl.textContent.length > 20000) logEl.textContent = logEl.textContent.slice(-15000); logEl.scrollTop = logEl.scrollHeight; }
  }
  function msg(text, cls) { var m = $('msg'); m.textContent = text; m.className = cls || ''; }
  window.addEventListener('error', function (e) { L('WINDOW ERROR: ' + e.message); });
  window.addEventListener('unhandledrejection', function (e) { L('UNHANDLED REJECTION: ' + (e.reason && (e.reason.stack || e.reason.message) || e.reason)); });
  $('logcopy').onclick = function () {
    try { navigator.clipboard.writeText(logEl.textContent).then(function () { L('log copied'); }, function () { L('clipboard refused: select the text and copy by hand'); }); }
    catch (e) { L('clipboard unavailable: select the text and copy by hand'); }
  };
  L('Bosconian web build ' + BUILD);

  /* ------------------------------------------------------------ the disk image: IndexedDB */
  var db = null, STORE = 'files', KEY = 'dim';
  function idbOpen() {
    return new Promise(function (res) {
      try {
        var r = indexedDB.open('bosconian', 1);
        r.onupgradeneeded = function () { r.result.createObjectStore(STORE); };
        r.onsuccess = function () { db = r.result; res(); };
        r.onerror = function () { L('indexedDB unavailable (' + r.error + '): the image will not be kept across reloads'); res(); };
      } catch (e) { L('indexedDB unavailable (' + e + ')'); res(); }
    });
  }
  function idb(mode, fn) {
    return new Promise(function (res) {
      if (!db) return res(null);
      try {
        var tx = db.transaction(STORE, mode), rq = fn(tx.objectStore(STORE));
        tx.oncomplete = function () { res(rq ? rq.result : null); };
        tx.onerror = tx.onabort = function () { L('indexedDB error: ' + tx.error); res(null); };
      } catch (e) { L('indexedDB error: ' + e); res(null); }
    });
  }

  /* ------------------------------------------------------------ disk image checks */
  var crcTab = null;
  function crc32(d) {
    var c, n, k, r = 0xFFFFFFFF;
    if (!crcTab) {
      crcTab = new Uint32Array(256);
      for (n = 0; n < 256; n++) { c = n; for (k = 0; k < 8; k++) c = c & 1 ? 0xEDB88320 ^ (c >>> 1) : c >>> 1; crcTab[n] = c >>> 0; }
    }
    for (n = 0; n < d.length; n++) r = crcTab[(r ^ d[n]) & 255] ^ (r >>> 8);
    return (r ^ 0xFFFFFFFF) >>> 0;
  }
  function isDisk(d) {     /* same test as dim_open_mem(): DIM header, or a raw 2HD image */
    if (d.length >= 256 && String.fromCharCode.apply(null, d.subarray(0xAB, 0xAB + 11)) === 'DIFC HEADER') return true;
    return d.length === 1261568;
  }
  function hex8(n) { return ('0000000' + n.toString(16).toUpperCase()).slice(-8); }
  function identify(d) {
    var c = crc32(d), i;
    for (i = 0; i < KNOWN.length; i++) if (KNOWN[i].size === d.length && KNOWN[i].crc === c) return { known: KNOWN[i], crc: c };
    return { known: null, crc: c };
  }

  /* ------------------------------------------------------------ zip (the browser's DecompressionStream does the Deflate part) */
  function isZip(h) { return h.length >= 4 && h[0] === 0x50 && h[1] === 0x4B && h[2] === 3 && h[3] === 4; }
  function unzip(z) {
    var v = new DataView(z.buffer, z.byteOffset, z.byteLength), i, n, pick = null;
    for (i = z.length - 22; i >= Math.max(0, z.length - 22 - 65535); i--) if (v.getUint32(i, true) === 0x06054B50) break;
    if (i < 0) return Promise.reject(new Error('not a zip file'));
    var count = v.getUint16(i + 10, true), pos = v.getUint32(i + 16, true);
    for (n = 0; n < count && pos + 46 <= z.length && v.getUint32(pos, true) === 0x02014B50; n++) {
      var method = v.getUint16(pos + 10, true), csize = v.getUint32(pos + 20, true), usize = v.getUint32(pos + 24, true);
      var nl = v.getUint16(pos + 28, true), el = v.getUint16(pos + 30, true), cl = v.getUint16(pos + 32, true), off = v.getUint32(pos + 42, true);
      var name = new TextDecoder().decode(z.subarray(pos + 46, pos + 46 + nl));
      pos += 46 + nl + el + cl;
      if (/\.(dim|xdf|hdm|hdf)$/i.test(name) || usize === 1261824 || usize === 1261568) { pick = { method: method, csize: csize, off: off, name: name }; break; }
    }
    if (!pick) return Promise.reject(new Error('no disk image (.dim) in the zip'));
    L('zip: using ' + pick.name);
    var start = pick.off + 30 + v.getUint16(pick.off + 26, true) + v.getUint16(pick.off + 28, true), data = z.subarray(start, start + pick.csize);
    if (pick.method === 0) return Promise.resolve(data);
    if (pick.method !== 8) return Promise.reject(new Error('zip method ' + pick.method + ' is not supported'));
    if (typeof DecompressionStream === 'undefined') return Promise.reject(new Error('this browser cannot unzip: pick the .dim file itself'));
    return new Response(new Blob([data]).stream().pipeThrough(new DecompressionStream('deflate-raw'))).arrayBuffer().then(function (b) { return new Uint8Array(b); });
  }

  /* ------------------------------------------------------------ the chosen image */
  var dim = null;                                          /* Uint8Array */
  function setDim(bytes, source, persist) {
    if (!isDisk(bytes)) { msg('That file is not an X68000 disk image (.dim). ' + bytes.length + ' bytes.', 'err'); return false; }
    var id = identify(bytes);
    dim = bytes;
    if (id.known) msg('Recognised: ' + id.known.name + ' (' + source + ').');
    else msg('Not the image the engine was written against (' + bytes.length + ' bytes, CRC-32 ' + hex8(id.crc) + '). It is tried anyway; expect missing files or wrong sound. See the README.', 'warn');
    L('disk image: ' + bytes.length + ' bytes, CRC-32 ' + hex8(id.crc) + (id.known ? ' = ' + id.known.name : ' (unknown)'));
    $('start').disabled = false;
    $('intro').style.display = 'none';
    if (persist) idb('readwrite', function (s) { return s.put(bytes.slice(), KEY); }).then(function () { $('forget').style.display = ''; });
    return true;
  }
  function takeFile(f) {
    if (!f) return;
    msg('Reading ' + f.name + '...');
    f.arrayBuffer().then(function (b) {
      var u = new Uint8Array(b);
      return isZip(u) ? unzip(u) : u;
    }).then(function (u) { setDim(u, f.name, true); }, function (e) { msg(String(e && e.message || e), 'err'); L('file error: ' + e); });
  }
  $('pick').onchange = function () { takeFile(this.files && this.files[0]); this.value = ''; };
  var drop = $('drop');
  ['dragenter', 'dragover'].forEach(function (t) { document.addEventListener(t, function (e) { e.preventDefault(); drop.className = 'over'; }); });
  ['dragleave', 'drop'].forEach(function (t) { document.addEventListener(t, function (e) { e.preventDefault(); drop.className = ''; }); });
  document.addEventListener('drop', function (e) { if (!running) takeFile(e.dataTransfer && e.dataTransfer.files && e.dataTransfer.files[0]); });
  $('forget').onclick = function () {
    idb('readwrite', function (s) { return s.delete(KEY); }).then(function () {
      dim = null; $('start').disabled = true; $('forget').style.display = 'none'; $('intro').style.display = '';
      msg('Stored image removed. Choose the disk image again.');
    });
  };

  /* ------------------------------------------------------------ WebAssembly: a tiny WASI (no files; stdout / stderr go to the log) */
  var ex = null, memory = null, wasmMod = null, running = false, dead = false;
  function Exit(code) { this.code = code; }
  function dv() { return new DataView(memory.buffer); }
  var outBuf = '', td = new TextDecoder();
  var E = { BADF: 8, NOENT: 44, NOSYS: 52 };
  var wasi = {
    args_sizes_get: function (a, b) { var v = dv(); v.setUint32(a, 0, true); v.setUint32(b, 0, true); return 0; },
    args_get: function () { return 0; },
    environ_sizes_get: function (a, b) { var v = dv(); v.setUint32(a, 0, true); v.setUint32(b, 0, true); return 0; },
    environ_get: function () { return 0; },
    clock_res_get: function (id, p) { dv().setBigUint64(p, 1000n, true); return 0; },
    clock_time_get: function (id, prec, p) {
      var ns = id === 0 ? Date.now() * 1e6 : performance.now() * 1e6;
      dv().setBigUint64(p, BigInt(Math.floor(ns)), true);
      return 0;
    },
    random_get: function (p, n) { crypto.getRandomValues(new Uint8Array(memory.buffer, p, n)); return 0; },
    proc_exit: function (code) { throw new Exit(code); },
    fd_prestat_get: function () { return E.BADF; },          /* no preopened folders: fopen() simply fails, the engine has no files here */
    fd_prestat_dir_name: function () { return E.BADF; },
    fd_fdstat_get: function (fd, p) {
      if (fd > 2) return E.BADF;
      var v = dv(), i;
      for (i = 0; i < 24; i += 8) v.setBigUint64(p + i, 0n, true);
      v.setUint8(p, 2);                                      /* character device */
      v.setBigUint64(p + 8, 0x40n, true);                    /* rights: fd_write */
      return 0;
    },
    fd_close: function () { return 0; },
    fd_seek: function () { return 70; },                     /* ESPIPE */
    fd_read: function () { return E.BADF; },
    path_open: function () { return E.NOENT; },
    fd_write: function (fd, iov, cnt, outp) {
      var v = dv(), n = 0, i, ptr, len, text = '';
      for (i = 0; i < cnt; i++) {
        ptr = v.getUint32(iov + i * 8, true); len = v.getUint32(iov + i * 8 + 4, true);
        text += td.decode(new Uint8Array(memory.buffer, ptr, len), { stream: true }); n += len;
      }
      v.setUint32(outp, n, true);
      if (fd === 1 || fd === 2) {
        outBuf += text;
        while ((i = outBuf.indexOf('\n')) >= 0) { L((fd === 2 ? 'stderr: ' : '') + outBuf.slice(0, i)); outBuf = outBuf.slice(i + 1); }
      }
      return 0;
    }
  };
  var env = {
    js_hi_load: function (p) {
      try {
        var s = localStorage.getItem(HI_KEY), a = new Uint8Array(memory.buffer, p, 7), i;
        if (!s || !/^[0-9]{7}$/.test(s)) return 0;
        for (i = 0; i < 7; i++) a[i] = s.charCodeAt(i) - 48;
        return 1;
      } catch (e) { return 0; }
    },
    js_hi_save: function (p) {
      try { var a = new Uint8Array(memory.buffer, p, 7), s = '', i; for (i = 0; i < 7; i++) s += String.fromCharCode(48 + (a[i] % 10)); localStorage.setItem(HI_KEY, s); } catch (e) {}
    }
  };
  function loadWasm() {
    return fetch('bosconian.wasm?v=' + BUILD).then(function (r) {
      if (!r.ok) throw new Error('bosconian.wasm: HTTP ' + r.status);
      return r.arrayBuffer();
    }).then(function (buf) { return WebAssembly.compile(buf); }).then(function (m) {
      wasmMod = m;
      var imports = { env: env, wasi_snapshot_preview1: {} };
      WebAssembly.Module.imports(m).forEach(function (im) {
        if (im.module === 'wasi_snapshot_preview1') imports.wasi_snapshot_preview1[im.name] = wasi[im.name] || function () { return E.NOSYS; };
        else if (im.module === 'env' && !env[im.name]) env[im.name] = function () { return 0; };
      });
      return WebAssembly.instantiate(m, imports);
    }).then(function (inst) {
      ex = inst.exports; memory = ex.memory;
      if (ex._initialize) ex._initialize();                    /* WASI reactor */
      else if (ex._start) { try { ex._start(); } catch (e) { if (!(e instanceof Exit)) throw e; } }   /* command fallback: main() returns at once */
      L('bosconian.wasm ready (' + (ex._initialize ? 'reactor' : 'command') + ')');
    });
  }

  /* ------------------------------------------------------------ input */
  var keys = {}, padBits = 0;
  var HANDLED = /^(Arrow(Up|Down|Left|Right)|Numpad[0-9]|Space|KeyZ|KeyX|KeyP|F[1-5]|Escape)$/;
  function inputBits() {
    var k = keys, b = 0;
    if (k.Numpad7 || k.Numpad8 || k.Numpad9 || k.ArrowUp) b |= TI_UP;
    if (k.Numpad1 || k.Numpad2 || k.Numpad3 || k.ArrowDown) b |= TI_DOWN;
    if (k.Numpad7 || k.Numpad4 || k.Numpad1 || k.ArrowLeft) b |= TI_LEFT;
    if (k.Numpad9 || k.Numpad6 || k.Numpad3 || k.ArrowRight) b |= TI_RIGHT;
    if (k.Space || k.KeyZ || k.KeyX || k.F1 || k.F2 || k.F3) b |= TI_FIRE;
    if (k.Escape || k.KeyP) b |= TI_PAUSE;
    if (k.F3 && k.F4 && k.F5) b |= TI_EGG;                   /* the pause-screen combo of 0x4D2 */
    var gp = navigator.getGamepads ? navigator.getGamepads() : [], i, g;
    for (i = 0; i < gp.length; i++) {
      g = gp[i]; if (!g || !g.connected) continue;
      var bt = function (n) { return g.buttons[n] && g.buttons[n].pressed; }, ax = g.axes[0] || 0, ay = g.axes[1] || 0;
      if (bt(12) || ay < -0.5) b |= TI_UP;
      if (bt(13) || ay > 0.5) b |= TI_DOWN;
      if (bt(14) || ax < -0.5) b |= TI_LEFT;
      if (bt(15) || ax > 0.5) b |= TI_RIGHT;
      if (bt(0) || bt(1) || bt(2) || bt(3)) b |= TI_FIRE;
      if (bt(9)) b |= TI_PAUSE;
    }
    return b | padBits;
  }
  window.addEventListener('keydown', function (e) {
    if (e.altKey && e.code === 'Enter') { e.preventDefault(); if (!e.repeat) toggleFs(); return; }
    if (!running || !HANDLED.test(e.code)) return;
    if (e.ctrlKey || e.metaKey) return;
    e.preventDefault(); keys[e.code] = true;
  });
  window.addEventListener('keyup', function (e) { if (HANDLED.test(e.code)) { keys[e.code] = false; if (running) e.preventDefault(); } });
  window.addEventListener('blur', function () { keys = {}; padBits = 0; });

  /* touch pad: shown on touch devices, hidden with the button in the bar */
  var padOn = false, padBuilt = false;
  function buildPad() {
    if (padBuilt) return; padBuilt = true;
    var defs = [['▲', TI_UP, 'left:70px;bottom:128px'], ['▼', TI_DOWN, 'left:70px;bottom:16px'], ['◀', TI_LEFT, 'left:14px;bottom:72px'], ['▶', TI_RIGHT, 'left:126px;bottom:72px'],
                ['FIRE', TI_FIRE, 'right:18px;bottom:60px'], ['II', TI_PAUSE, 'right:18px;bottom:140px']];
    defs.forEach(function (d) {
      var el = document.createElement('div'), n = 0;
      el.className = 'k'; el.textContent = d[0]; el.style.cssText = d[2];
      el.addEventListener('pointerdown', function (e) { e.preventDefault(); try { el.setPointerCapture(e.pointerId); } catch (x) {} padBits |= d[1]; el.classList.add('on'); });
      var up = function (e) { e.preventDefault(); padBits &= ~d[1]; el.classList.remove('on'); };
      el.addEventListener('pointerup', up); el.addEventListener('pointercancel', up); el.addEventListener('lostpointercapture', up);
      $('pad').appendChild(el);
    });
  }
  function applyPad() { if (padOn) buildPad(); $('pad').style.display = running && padOn ? 'block' : 'none'; if (!padOn) padBits = 0; }
  $('padtoggle').onclick = function () { padOn = !padOn; applyPad(); };
  padOn = !!(window.matchMedia && matchMedia('(pointer:coarse)').matches);

  /* ------------------------------------------------------------ screen */
  var canvas = $('canvas'), c2d = canvas.getContext('2d', { alpha: false }), img = c2d.createImageData(W, H);
  function toggleFs() {
    var el = document.documentElement;
    if (document.fullscreenElement || document.webkitFullscreenElement) { (document.exitFullscreen || document.webkitExitFullscreen).call(document); }
    else if (el.requestFullscreen) el.requestFullscreen(); else if (el.webkitRequestFullscreen) el.webkitRequestFullscreen();
  }
  $('fs').onclick = toggleFs;
  function resize() {
    var r = $('stage').getBoundingClientRect(), dpr = window.devicePixelRatio || 1;
    var s = Math.min(r.width * dpr / W, r.height * dpr / H);
    if (!(s > 0)) return;
    if (s >= 1) s = Math.floor(s);                          /* whole device pixels per game pixel while the window allows it */
    canvas.style.width = Math.floor(W * s / dpr) + 'px';
    canvas.style.height = Math.floor(H * s / dpr) + 'px';
  }
  window.addEventListener('resize', resize);
  document.addEventListener('fullscreenchange', resize);

  /* ------------------------------------------------------------ sound */
  var actx = null, node = null;
  function audioCreate() {                                  /* inside the click: browsers only start audio from a user gesture */
    var AC = window.AudioContext || window.webkitAudioContext;
    if (!AC) { L('no Web Audio: the game runs without sound'); return; }
    try { actx = new AC({ sampleRate: AUDIO_RATE, latencyHint: 'interactive' }); } catch (e) { actx = new AC(); }
    if (actx.resume) actx.resume();
  }
  function audioAttach() {
    if (!actx) return;
    var rate = ex.bos_audio_rate(), step = rate / actx.sampleRate, q = null, qi = MIX_BLOCK, pl = 0, pr = 0, cl = 0, cr = 0, frac = 1, failed = false;
    node = actx.createScriptProcessor(AUDIO_BUF, 0, 2);
    function pull() {
      if (qi >= MIX_BLOCK) { ex.bos_audio_mix(MIX_BLOCK); q = new Int16Array(memory.buffer, ex.bos_audio_buf(), MIX_BLOCK * 2); qi = 0; }
      pl = cl; pr = cr; cl = q[qi * 2] / 32768; cr = q[qi * 2 + 1] / 32768; qi++;
    }
    node.onaudioprocess = function (e) {
      var Lc = e.outputBuffer.getChannelData(0), Rc = e.outputBuffer.getChannelData(1), n = Lc.length, i;
      if (!running || failed) { Lc.fill(0); Rc.fill(0); return; }
      try {
        for (i = 0; i < n; i++) {
          while (frac >= 1) { pull(); frac -= 1; }
          Lc[i] = pl + (cl - pl) * frac; Rc[i] = pr + (cr - pr) * frac;     /* linear resampling when the device is not at 44100 Hz */
          frac += step;
        }
      } catch (x) { failed = true; L('audio stopped: ' + x); }
    };
    node.connect(actx.destination);
    if (actx.state === 'suspended') actx.resume();
    L('audio: ' + actx.sampleRate + ' Hz device, engine ' + rate + ' Hz');
  }
  document.addEventListener('visibilitychange', function () {
    if (!running) return;
    if (document.hidden) { try { ex.bos_flush(); } catch (e) {} if (actx && actx.suspend) actx.suspend(); }
    else if (actx && actx.resume) actx.resume();
  });
  window.addEventListener('pagehide', function () { if (running && ex) { try { ex.bos_flush(); } catch (e) {} } });

  /* ------------------------------------------------------------ run */
  function frame(t) {
    if (!running) return;
    requestAnimationFrame(frame);
    try {
      ex.bos_frame(t, inputBits());
      img.data.set(new Uint8Array(memory.buffer, ex.bos_fb(), W * H * 4));
      c2d.putImageData(img, 0, 0);
    } catch (e) { running = false; dead = true; L('STOPPED: ' + (e && e.stack || e)); $('setup').style.display = ''; canvas.style.display = 'none'; msg('The engine stopped (see the log). Reload the page to try again.', 'err'); }
  }
  var starting = false;
  $('start').onclick = function () {
    if (starting || running || !dim) return;
    starting = true; $('start').disabled = true;
    audioCreate();                                         /* before any await */
    msg('Starting...');
    ready.then(function () {
      var n = dim.length, p = ex.bos_alloc(n);
      if (!p) throw new Error('out of memory for the disk image');
      new Uint8Array(memory.buffer, p, n).set(dim);          /* bos_start takes the buffer over */
      var rc = ex.bos_start(p, n, -new Date().getTimezoneOffset());
      if (rc) throw new Error(['', 'not a disk image', 'a file the engine needs is missing on this image (see the log)', 'the sound data is missing on this image (see the log)'][rc] || 'start failed (' + rc + ')');
      audioAttach();
      running = true; starting = false;
      $('setup').style.display = 'none'; canvas.style.display = 'block'; $('bar').style.display = 'flex';
      applyPad(); resize();
      requestAnimationFrame(frame);
    }).catch(function (e) { starting = false; $('start').disabled = false; msg(String(e && e.message || e), 'err'); L('start failed: ' + (e && e.stack || e)); });
  };

  /* data/ listing (python -m http.server and most dev servers print one): the first link ending in .dim; else data/Bosconian.dim. Rejects when neither exists. */
  function findLocal() {
    var opt = { cache: 'no-store' };
    return fetch('data/', opt).then(function (r) { return r.ok ? r.text() : ''; }, function () { return ''; }).then(function (html) {
      var m = /href="([^"?#]+\.dim)"/i.exec(html), url = m ? 'data/' + decodeURIComponent(m[1]).split('/').pop() : 'data/Bosconian.dim';
      return fetch(url, opt).then(function (r) { if (!r.ok) throw 0; return r; });
    });
  }

  /* ------------------------------------------------------------ boot */
  var ready = loadWasm();
  ready.catch(function (e) { msg('Cannot load the engine: ' + (e && e.message || e), 'err'); L('wasm load failed: ' + (e && e.stack || e)); });
  idbOpen().then(function () { return idb('readonly', function (s) { return s.get(KEY); }); }).then(function (v) {
    if (v) {
      var u = v instanceof Uint8Array ? v : new Uint8Array(v);
      $('forget').style.display = '';
      if (setDim(u, 'stored in this browser', false)) return;
    }
    return findLocal().then(function (r) {                                       /* a staged folder (build.sh) has the image in data/ next to the page, under any name */
      return r.arrayBuffer().then(function (buf) { setDim(new Uint8Array(buf), r.url.split('/').pop() + ' next to this page', false); });
    }).catch(function () { msg('Choose the disk image to begin.'); });
  });
})();

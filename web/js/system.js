/* zftpd web — System view. */
(function (ZF) {
  'use strict';

  var T = ZF.t;
  var el = ZF.el;
  var api = ZF.api;
  var $ = ZF.byId;

  var dom = {
    updated: $('sys-updated'),
    refresh: $('sys-refresh'),
    stats: $('sys-stats'),
    server: $('sys-server'),
    fanRange: $('fan-range'),
    fanValue: $('fan-value'),
    fanApply: $('fan-apply'),
    netReset: $('net-reset'),
    discRow: $('disc-setting'),
    discEject: $('disc-eject'),
    notifyForm: $('notify-form'),
    notifyText: $('notify-text'),
    procSection: $('sys-proc-section'),
    procCount: $('proc-count'),
    procRefresh: $('proc-refresh'),
    procList: $('proc-list')
  };

  var SUB = dom.updated.textContent;
  var timer = null;
  var visible = false;
  var procs = [];
  var showAllProcs = false;
  var PROC_LIMIT = 25;

  function settle(p) {
    return p.then(function (v) { return { ok: true, value: v }; }, function (e) { return { ok: false, error: e }; });
  }

  /* ── Overview ───────────────────────────────────────────────────────── */

  function card(label, value, unit, meta, pct, levels) {
    var node = el('div', { class: 'stat' }, el('div', { class: 'stat-label', text: label }));
    var v = el('div', { class: 'stat-value' });
    v.appendChild(document.createTextNode(value));
    if (unit) v.appendChild(el('small', { text: unit }));
    node.appendChild(v);
    if (typeof pct === 'number') {
      var lv = levels || [85, 95];
      var cls = pct >= lv[1] ? ' is-danger' : pct >= lv[0] ? ' is-warn' : '';
      node.appendChild(el('div', { class: 'meter' + cls, role: 'meter', 'aria-valuemin': '0', 'aria-valuemax': '100', 'aria-valuenow': String(Math.round(pct)), 'aria-label': label },
        el('span', { style: 'width:' + pct.toFixed(1) + '%' })));
    }
    if (meta) node.appendChild(el('div', { class: 'stat-meta', text: meta }));
    return node;
  }

  function unavailable(label) {
    return card(label, '\u2014', null, T('Not available on this system'));
  }

  function splitBytes(n) {
    var s = ZF.bytes(n);
    var i = s.lastIndexOf(' ');
    return i > 0 ? [s.slice(0, i), s.slice(i + 1)] : [s, ''];
  }

  function renderStats(r) {
    ZF.clear(dom.stats);
    var st = r.stats.ok ? r.stats.value : null;
    var ram = r.ram.ok ? r.ram.value : null;
    var sys = r.sys.ok ? r.sys.value : null;

    if (st && st.disk_total > 0) {
      var used = st.disk_total - st.disk_free;
      var pct = ZF.percent(used, st.disk_total);
      var free = splitBytes(st.disk_free);
      dom.stats.appendChild(card(T('Storage'), free[0], T('{0} free', free[1]), T('{0}% of {1} used', Math.round(pct), ZF.bytes(st.disk_total)) + (st.disk_path ? ' \u00b7 ' + st.disk_path : ''), pct));
    } else {
      dom.stats.appendChild(unavailable(T('Storage')));
    }

    if (ram && ram.total > 0) {
      var rp = ZF.percent(ram.used, ram.total);
      var ru = splitBytes(ram.used);
      var extra = [];
      if (ram.cached) extra.push(T('{0} cached', ZF.bytes(ram.cached)));
      if (ram.free) extra.push(T('{0} free', ZF.bytes(ram.free)));
      dom.stats.appendChild(card(T('Memory'), ru[0], T('{0} of {1}', ru[1], ZF.bytes(ram.total)), extra.join(' \u00b7 '), rp, [80, 92]));
    } else {
      dom.stats.appendChild(unavailable(T('Memory')));
    }

    var temp = sys && typeof sys.cpu_temp === 'number' ? sys.cpu_temp : (st && typeof st.cpu_temp === 'number' ? st.cpu_temp : null);
    if (temp !== null && temp > 0) {
      dom.stats.appendChild(card(T('CPU temperature'), String(Math.round(temp)), '\u00b0C',
        T('Fan threshold {0} \u00b0C', ZF.settings.fanThreshold || 60), Math.min(100, temp), [75, 85]));
    } else {
      dom.stats.appendChild(unavailable(T('CPU temperature')));
    }

    if (sys && sys.uptime_seconds > 0) {
      var since = sys.boot_epoch ? new Date(sys.boot_epoch * 1000) : null;
      dom.stats.appendChild(card(T('Uptime'), ZF.duration(sys.uptime_seconds), null,
        since && !isNaN(since.getTime()) ? T('Since {0}', since.toLocaleString()) : null));
    } else {
      dom.stats.appendChild(unavailable(T('Uptime')));
    }
  }

  function renderServer(status) {
    ZF.clear(dom.server);
    function row(k, v) {
      dom.server.appendChild(el('dt', { text: k }));
      dom.server.appendChild(el('dd', null, v));
    }
    var s = status || api.info || {};
    row(T('Version'), s.version ? 'zftpd ' + s.version : '\u2014');
    row(T('Address'), el('span', { class: 'mono', text: location.host }));
    row(T('Process ID'), s.pid ? String(s.pid) : '\u2014');
    row(T('Instance'), el('span', { class: 'mono', text: s.instance_id || '\u2014' }));
    row(T('Changes from browser'), api.csrf() ? T('Allowed') : T('Disabled in this build (read-only)'));
  }

  function refresh() {
    clearTimeout(timer);
    return Promise.all([
      settle(api.stats('/')),
      settle(api.ram()),
      settle(api.system()),
      settle(api.status())
    ]).then(function (res) {
      renderStats({ stats: res[0], ram: res[1], sys: res[2] });
      renderServer(res[3].ok ? res[3].value : null);
      var t = new Date();
      dom.updated.textContent = T('Updated {0}', t.toLocaleTimeString());
    }).then(schedule, schedule);
  }

  function schedule() {
    clearTimeout(timer);
    if (!visible) return;
    timer = setTimeout(function () {
      if (document.hidden || !api.ready()) { schedule(); return; }
      refresh();
    }, 5000);
  }

  /* ── Maintenance ────────────────────────────────────────────────────── */

  function renderFan() {
    dom.fanValue.textContent = dom.fanRange.value + ' \u00b0C';
  }

  dom.fanRange.value = String(ZF.settings.fanThreshold || 60);
  renderFan();
  dom.fanRange.addEventListener('input', renderFan);
  dom.fanApply.addEventListener('click', function () {
    var v = parseInt(dom.fanRange.value, 10);
    dom.fanApply.disabled = true;
    api.fan(v).then(function (res) {
      var applied = res && typeof res.threshold === 'number' ? res.threshold : v;
      ZF.setSetting('fanThreshold', applied);
      dom.fanRange.value = String(applied);
      renderFan();
      ZF.toast(T('Fan threshold set to {0} \u00b0C', applied), { type: 'success' });
    }, function (e) {
      ZF.toastError(e, T('Could not set the fan threshold'));
    }).then(function () { dom.fanApply.disabled = false; });
  });

  dom.netReset.addEventListener('click', function () {
    ZF.confirm({
      title: T('Restart network listeners?'),
      message: T('The FTP listening sockets are recreated. Connected FTP clients are disconnected and need to reconnect. This page stays connected.'),
      confirmLabel: T('Restart')
    }).then(function (ok) {
      if (!ok) return;
      api.networkReset().then(function (res) {
        ZF.toast(T(res && res.message) || T('Network listeners restarted'), { type: 'success' });
      }, function (e) { ZF.toastError(e, T('Restart failed')); });
    });
  });

  /* ── Blu-ray drive ──────────────────────────────────────────────────── */

  if (dom.discEject) {
    dom.discEject.addEventListener('click', function () {
      ZF.confirm({
        title: T('Eject the disc?'),
        message: T('The Blu-ray tray opens. Make sure no disc game is running.'),
        confirmLabel: T('Eject')
      }).then(function (ok) {
        if (!ok) return;
        api.discEject().then(function (res) {
          ZF.toast(T(res && res.message) || T('Disc ejected'), { type: 'success' });
        }, function (e) { ZF.toastError(e, T('Eject failed')); });
      });
    });

    /* Digital Edition consoles expose no drive node: keep the action hidden. */
    api.discState().then(function (res) {
      if (dom.discRow) dom.discRow.hidden = !(res && res.present);
    }, function () {});
  }

  dom.notifyForm.addEventListener('submit', function (e) {
    e.preventDefault();
    var text = dom.notifyText.value.trim();
    if (!text) { dom.notifyText.focus(); return; }
    api.notify(text).then(function () {
      dom.notifyText.value = '';
      ZF.toast(T('Notification sent to the console'), { type: 'success' });
    }, function (err) { ZF.toastError(err, T('Could not send the notification')); });
  });

  /* ── Processes ──────────────────────────────────────────────────────── */

  function loadProcs() {
    return api.processes().then(function (list) {
      procs = list instanceof Array ? list : [];
      renderProcs();
    }, function () {
      procs = [];
      renderProcs();
    });
  }

  function renderProcs() {
    dom.procSection.hidden = !procs.length;
    if (!procs.length) return;
    var list = procs.slice().sort(function (a, b) { return (b.mem_mb || 0) - (a.mem_mb || 0); });
    dom.procCount.textContent = ZF.plural(list.length, 'process', 'processes');
    var shown = showAllProcs ? list : list.slice(0, PROC_LIMIT);

    var tbody = el('tbody');
    for (var i = 0; i < shown.length; i++) {
      (function (p) {
        tbody.appendChild(el('tr', null, [
          el('td', { class: 'col-pid', text: String(p.pid) }),
          el('td', { text: p.name || '', title: p.name || '' }),
          el('td', { class: 'muted', text: p.user || '' }),
          el('td', { class: 'ta-r num', text: typeof p.mem_mb === 'number' ? p.mem_mb.toFixed(1).replace('.', ZF.decimal) + ' MB' : '' }),
          el('td', { class: 'muted', text: p.status || '' }),
          el('td', { class: 'ta-r' }, p.killable ? ZF.button({
            label: T('End'), size: 'sm', kind: 'ghost', cls: 'btn-danger-text',
            onclick: function () { kill(p); }
          }) : null)
        ]));
      })(shown[i]);
    }
    var table = el('table', { class: 'table proc-table' }, [
      el('colgroup', null, [
        el('col', { style: 'width:84px' }), el('col'), el('col', { style: 'width:120px' }),
        el('col', { style: 'width:110px' }), el('col', { style: 'width:110px' }), el('col', { style: 'width:80px' })
      ]),
      el('thead', null, el('tr', null, [
        el('th', { text: 'PID' }), el('th', { text: T('Name') }), el('th', { text: T('User') }),
        el('th', { class: 'ta-r', text: T('Memory') }), el('th', { text: T('State') }), el('th', null, el('span', { class: 'sr-only', text: T('Actions') }))
      ])),
      tbody
    ]);
    ZF.clear(dom.procList).appendChild(table);
    if (list.length > PROC_LIMIT) {
      dom.procList.appendChild(el('div', { class: 'empty-inline' }, el('button', {
        type: 'button', class: 'link-btn',
        text: showAllProcs ? T('Show top {0}', PROC_LIMIT) : T('Show all {0} processes', list.length),
        onclick: function () { showAllProcs = !showAllProcs; renderProcs(); }
      })));
    }
  }

  function kill(p) {
    ZF.confirm({
      title: T('End \u201c{0}\u201d?', p.name),
      message: T('Process {0} is terminated immediately. Unsaved data in that process is lost.', p.pid),
      confirmLabel: T('End process'),
      danger: true
    }).then(function (ok) {
      if (!ok) return;
      api.killProcess(p.pid).then(function (res) {
        if (res && res.success === false) throw new Error(T('The process could not be ended.'));
        ZF.toast(T('Process {0} ended', p.pid), { type: 'success' });
        setTimeout(loadProcs, 400);
      }, function (e) { ZF.toastError(e, T('Could not end the process')); });
    });
  }

  dom.refresh.addEventListener('click', function () { refresh(); loadProcs(); });
  dom.procRefresh.addEventListener('click', loadProcs);

  ZF.views.system = {
    title: T('System'),
    enter: function () {
      visible = true;
      dom.updated.textContent = SUB;
      renderServer(null);
      refresh();
      loadProcs();
    },
    leave: function () {
      visible = false;
      clearTimeout(timer);
    }
  };
})(ZF);

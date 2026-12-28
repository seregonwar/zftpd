/* zftpd web — Transfers view: server-side URL downloads and session jobs. */
(function (ZF) {
  'use strict';

  var T = ZF.t;
  var el = ZF.el;
  var api = ZF.api;
  var $ = ZF.byId;

  var dom = {
    view: $('view-transfers'),
    form: $('dl-form'),
    url: $('dl-url'),
    hint: $('dl-url-hint'),
    dest: $('dl-dest'),
    destText: $('dl-dest-text'),
    start: $('dl-start'),
    count: $('dl-count'),
    list: $('dl-list'),
    dumpSection: $('dump-section'),
    dumpList: $('dump-list'),
    pkgSection: $('pkg-section'),
    pkgList: $('pkg-list'),
    orphanSection: $('orphan-section'),
    orphanCount: $('orphan-count'),
    orphanList: $('orphan-list'),
    jobsCount: $('jobs-count'),
    jobsClear: $('jobs-clear'),
    jobsList: $('jobs-list')
  };

  var installTimer = null;

  var confirmPrompted = '';

  function renderInstall(st) {
    if (!dom.pkgSection) return;

    if (st && st.needs_confirm) {
      var key = st.title_id || st.path;
      if (key && key !== confirmPrompted) {
        confirmPrompted = key;
        ZF.confirm({
          title: T('Already installed'),
          message: T('{0} is already installed. Replace it with this package?', st.title_id || st.path),
          confirmLabel: T('Replace'),
          danger: true
        }).then(function (ok) {
          if (!ok) return;
          api.pkgInstall(st.path, st.slot === 1 ? 'extended' : 'internal', true)
            .catch(function (err) { ZF.toastError(err, T('Could not install the package')); });
        });
      }
      dom.pkgSection.hidden = true;
      return;
    }

    if (!st || (!st.active && !st.path)) {
      dom.pkgSection.hidden = true;
      return;
    }

    var failed = !!st.error;
    var completed = !st.active && !failed;
    var pct = completed ? 100 : st.length ? Math.max(0, Math.min(100, Math.round((st.transferred / st.length) * 100)))
                        : (st.progress || 0);
    ZF.clear(dom.pkgList);
    dom.pkgList.appendChild(el('div', { class: 'xfer' }, [
      el('div', { class: 'xfer-top' }, [
        el('div', { class: 'xfer-name', text: T('Install {0}', st.title_id || T('package')) }),
        el('span', { class: 'status status-' + (failed ? 'error' : completed ? 'done' : 'active'),
          text: failed ? T('Failed') : (completed ? T('Completed') : T('Installing')) })
      ]),
      el('div', { class: 'muted', text: st.path || '' }),
      failed ? el('div', { class: 'xfer-error', text: T(st.detail) || T('Installer error: {0}', st.error) }) : el('div', { class: 'progress' + (completed ? ' is-done' : ''),
        role: 'progressbar', 'aria-valuemin': '0', 'aria-valuemax': '100', 'aria-valuenow': String(pct) },
        el('span', { style: 'width:' + pct + '%' })),
      failed ? null : el('div', { class: 'xfer-meta', text: st.length
        ? T('{0} of {1}', ZF.bytes(st.transferred || 0), ZF.bytes(st.length)) + ' \u00b7 ' + pct + '%'
        : (st.active && st.detail ? T(st.detail) : pct + '%') })
    ]));
    dom.pkgSection.hidden = false;
  }

  function pollInstall() {
    clearTimeout(installTimer);
    /* Hidden behind the build flag, like the rest of the installer: skip the
     * request (the daemon answers 409 for it) and re-check later. */
    if (!ZF.features.pkgInstall) {
      installTimer = setTimeout(pollInstall, 15000);
      return;
    }
    api.installStatus().then(function (st) {
      renderInstall(st);
      installTimer = setTimeout(pollInstall, st && st.active ? 2000 : 10000);
    }, function () {
      installTimer = setTimeout(pollInstall, 15000);
    });
  }

  pollInstall();

  var HINT = dom.hint.textContent;
  var downloads = [];
  var rows = {};
  var timer = null;
  var visible = false;
  var loaded = false;
  var loadError = null;
  var pendingDeletes = {};
  var orphanTimer = null;
  var orphans = [];
  var dumpSample = null;

  function renderDump(st) {
    if (!st || !st.active) { dom.dumpSection.hidden = true; dumpSample = null; return; }
    var done = st.state === 'done' ? st.size : (st.bytes_done || 0);
    var total = st.size || 0;
    var pct = total ? Math.max(0, Math.min(100, ZF.percent(done, total))) : 0;
    var now = Date.now();
    var speed = dumpSample && dumpSample.id === st.id && now > dumpSample.time &&
      done >= dumpSample.bytes && st.state === 'running'
      ? (done - dumpSample.bytes) * 1000 / (now - dumpSample.time) : 0;
    if (!dumpSample || dumpSample.id !== st.id || done !== dumpSample.bytes)
      dumpSample = { id: st.id, bytes: done, time: now };
    var state = st.state || 'running';
    var label = { launching: T('Launching'), ready: T('Ready to download'), running: T('Dumping'),
      done: T('Completed'), failed: T('Failed') }[state] || state;
    var barClass = 'progress' + (state === 'done' ? ' is-done' :
      state === 'failed' ? ' is-error' : !total ? ' is-indeterminate' : '');
    var parts = [total ? T('{0} of {1}', ZF.bytes(done), ZF.bytes(total)) : T('Preparing files')];
    if (total) parts.push(Math.round(pct) + '%');
    if (speed > 0) {
      parts.push(ZF.rate(speed));
      if (total > done) parts.push(T('{0} left', ZF.duration((total - done) / speed)));
    }
    ZF.clear(dom.dumpList).appendChild(el('div', { class: 'xfer' }, [
      el('div', { class: 'xfer-icon' }, ZF.icon('download')),
      el('div', { class: 'xfer-main' }, [
        el('div', { class: 'xfer-top' }, [
          el('div', { class: 'xfer-name', text: T('Dump {0}', st.title_id || '') }),
          el('span', { class: 'status status-' + (state === 'failed' ? 'error' :
            state === 'done' ? 'done' : 'active'), text: label })
        ]),
        el('div', { class: 'xfer-sub', text: st.to_console ? T('Saving on console') : T('Sending to this PC') }),
        el('div', { class: barClass, role: 'progressbar', 'aria-valuemin': '0',
          'aria-valuemax': '100', 'aria-valuenow': String(Math.round(pct)) },
          el('span', { style: 'width:' + (total ? pct : 35) + '%' })),
        el('div', { class: 'xfer-meta', text: parts.join(' \u00b7 ') }),
        state === 'failed' ? el('div', { class: 'xfer-error', text: T(st.message) || T('Dump failed') }) : null
      ])
    ]));
    dom.dumpSection.hidden = false;
  }

  function dest() { return ZF.settings.downloadDest || '/'; }

  function renderDest() {
    dom.destText.textContent = dest();
    dom.dest.title = T('Save to {0} \u2014 click to change', dest());
  }

  /* ── Form ───────────────────────────────────────────────────────────── */

  function setHint(msg, isError) {
    dom.hint.textContent = msg || HINT;
    dom.hint.className = isError ? 'field-error' : 'field-hint';
    dom.url.className = 'input' + (isError ? ' is-invalid' : '');
  }

  function validUrl(v) {
    return /^(https?|ftps?):\/\/[^\s\/?#]+[^\s]*$/i.test(v) ||
      /^magnet:\?[^\s]*xt=urn:bt(ih|mh):[a-z0-9]+[^\s]*$/i.test(v);
  }

  dom.url.addEventListener('input', function () {
    if (dom.hint.className === 'field-error') setHint(null);
  });

  dom.dest.addEventListener('click', function () {
    ZF.pickFolder({ title: T('Save downloads to'), start: dest(), confirmLabel: T('Use this folder') }).then(function (p) {
      if (p) { ZF.setSetting('downloadDest', p); renderDest(); }
    });
  });

  dom.form.addEventListener('submit', function (e) {
    e.preventDefault();
    var url = dom.url.value.trim();
    if (!url) { setHint(T('Enter a URL.'), true); dom.url.focus(); return; }
    if (!validUrl(url)) { setHint(T('Enter a full HTTP, FTP or magnet link.'), true); dom.url.focus(); return; }
    dom.start.disabled = true;
    api.downloadStart(url, dest()).then(function (res) {
      if (res && res.ok === false) throw new Error(T(res.message) || T('Could not start the download'));
      dom.url.value = '';
      setHint(null);
      ZF.toast((res && res.queued ? T('Queued') : T('Download started')) +
        (res && res.name ? ': ' + res.name : ''), { type: 'success' });
      refresh();
    }, function (err) {
      setHint(err.message, true);
    }).then(function () { dom.start.disabled = false; });
  });

  /* ── Server downloads ───────────────────────────────────────────────── */

  function stateOf(d) {
    if (d.cancelled) return 'cancelled';
    if (d.error) return /cancel/i.test(d.error) ? 'cancelled' : 'error';
    if (d.done) return 'done';
    if (d.paused) return 'paused';
    if (d.queued) return 'queued';
    return 'active';
  }

  var LABEL = { active: T('Downloading'), queued: T('Queued'), paused: T('Paused'), done: T('Done'), error: T('Failed'), cancelled: T('Cancelled') };

  function DlRow(d) {
    this.id = d.id;
    this.name = el('div', { class: 'xfer-name' });
    this.status = el('span', { class: 'status' });
    this.sub = el('div', { class: 'xfer-sub' });
    this.destination = el('div', { class: 'xfer-sub xfer-destination' });
    this.bar = el('span');
    this.progress = el('div', { class: 'progress', role: 'progressbar', 'aria-valuemin': '0', 'aria-valuemax': '100' }, this.bar);
    this.meta = el('div', { class: 'xfer-meta' });
    this.err = el('div', { class: 'xfer-error', role: 'alert' });
    this.actions = el('div', { class: 'xfer-actions' });
    this.key = '';
    this.node = el('div', { class: 'xfer' }, [
      el('div', { class: 'xfer-icon' }, ZF.icon('download')),
      el('div', { class: 'xfer-main' }, [
        el('div', { class: 'xfer-top' }, [this.name, this.status]),
        this.sub, this.destination, this.progress, this.meta, this.err
      ]),
      this.actions
    ]);
  }

  DlRow.prototype.update = function (d) {
    var st = stateOf(d);
    var total = d.total_size || 0;
    var got = d.downloaded || 0;
    var pct = total > 0 ? ZF.percent(got, total) : (d.progress || 0);
    this.name.textContent = d.name || T('Download');
    this.name.title = d.name || '';
    this.status.className = 'status status-' + st;
    this.status.textContent = LABEL[st];
    this.sub.textContent = d.url || '';
    this.sub.title = d.url || '';
    var path = d.dst ? d.dst.replace(/\/$/, '') + '/' + (d.name || '') : '';
    this.destination.textContent = path ? T('Save to {0}', path) : '';
    this.destination.title = path;
    this.destination.hidden = !path;

    var cls = 'progress';
    if (st === 'done') { cls += ' is-done'; pct = 100; }
    else if (st === 'error') cls += ' is-error';
    else if (st === 'paused' || st === 'cancelled') cls += ' is-paused';
    else if (!total && !got) cls += ' is-indeterminate';
    this.progress.className = cls;
    this.progress.hidden = st === 'cancelled';
    this.bar.style.width = (cls.indexOf('is-indeterminate') >= 0 ? 35 : pct) + '%';
    this.progress.setAttribute('aria-valuenow', String(Math.round(pct)));

    var parts = [];
    if (st === 'queued') {
      parts.push(d.queue_position > 1 ? T('Waiting \u00b7 position {0}', d.queue_position) : T('Next in queue'));
      if (got) parts.push(T('{0} already saved', ZF.bytes(got)));
    } else if (st === 'active' || st === 'paused') {
      parts.push(total ? T('{0} of {1}', ZF.bytes(got), ZF.bytes(total)) : (got ? ZF.bytes(got) : T('Connecting\u2026')));
      if (st === 'active' && d.speed > 0) {
        parts.push(ZF.rate(d.speed));
        if (total > got) parts.push(T('{0} left', ZF.duration((total - got) / d.speed)));
      }
    } else if (st === 'done') {
      parts.push(ZF.bytes(total || got));
    }
    ZF.clear(this.meta);
    for (var i = 0; i < parts.length; i++) this.meta.appendChild(el('span', { text: parts[i] }));
    this.meta.hidden = !parts.length;
    this.err.textContent = st === 'error' ? T(d.error) : '';
    this.err.hidden = st !== 'error';

    var actionKey = st + '|' + (d.dst || '') + '|' + (d.name || '');
    if (actionKey !== this.key) {
      this.key = actionKey;
      ZF.clear(this.actions);
      var id = d.id;
      var self = this;
      var add = function (icon, label, fn) {
        self.actions.appendChild(ZF.button({ icon: icon, aria: label, title: label, kind: 'ghost', size: 'sm', onclick: fn }));
      };
      if (st === 'active' || st === 'paused' || st === 'queued') {
        add(st === 'paused' ? 'play' : 'pause', st === 'paused' ? T('Resume') : T('Pause'), function () { act(api.downloadPause, id); });
      } else if (st === 'error') {
        add('play', T('Retry download'), function () { act(api.downloadRetry, id); });
      }
      if (st !== 'done') {
        add('refresh', T('Start over from zero'), function () { deleteDownload(d, true); });
      } else if (d.dst && d.name) {
        add('folder', T('Show in Files'), function () {
          ZF.files.reveal(ZF.path.join(d.dst, d.name));
        });
      }
      add('trash', st === 'done' ? T('Remove from list') : T('Delete download and partial file'),
        function () { deleteDownload(d, false); });
    }
  };

  function waitUntilRemoved(id, attempts) {
    return api.downloadStatus().then(function (res) {
      var items = (res && res.downloads) || [];
      for (var i = 0; i < items.length; i++) {
        if (items[i].id === id) {
          if (attempts <= 0) throw new Error(T('Deletion is still in progress. Try again shortly.'));
          return new Promise(function (resolve) { setTimeout(resolve, 500); })
            .then(function () { return waitUntilRemoved(id, attempts - 1); });
        }
      }
    });
  }

  function deleteDownload(d, restart) {
    if (pendingDeletes[d.id]) return;
    var complete = stateOf(d) === 'done';
    var question = complete
      ? Promise.resolve(true)
      : ZF.confirm({
          title: restart ? T('Start download from zero?') : T('Delete unfinished download?'),
          message: restart
            ? T('This removes the saved partial file for {0} and starts the same link again from zero.', d.name || T('this download'))
            : T('This removes the saved partial file for {0}. You can then start it again from zero.', d.name || T('this download')),
          confirmLabel: restart ? T('Start over') : T('Delete download'),
          danger: true
        });
    question.then(function (confirmed) {
      if (!confirmed) return;
      pendingDeletes[d.id] = true;
      return api.downloadDelete(d.id).then(function () {
        if (!restart) {
          ZF.toast(complete ? T('Removed from list') : T('Partial download deleted'), { type: 'success' });
          return refresh();
        }
        return waitUntilRemoved(d.id, 120).then(function () {
          return api.downloadStart(d.url, d.dst);
        }).then(function () {
          ZF.toast(T('Download restarted from zero: {0}', d.name || T('file')), { type: 'success' });
          return refresh();
        });
      }).then(function () {
        delete pendingDeletes[d.id];
      }, function (e) {
        delete pendingDeletes[d.id];
        ZF.toastError(e);
        refresh();
      });
    });
  }

  function act(fn, id) {
    fn(id).then(refresh, function (e) { ZF.toastError(e); });
  }

  function render() {
    var list = downloads.slice().reverse();

    var active = 0;
    for (var a = 0; a < list.length; a++) { var s = stateOf(list[a]); if (s === 'active' || s === 'paused' || s === 'queued') active++; }
    dom.count.textContent = list.length ? (active ? T('{0} unfinished', active) : ZF.plural(list.length, 'download')) : '';

    var seen = {};
    var prev = null;
    for (var j = 0; j < list.length; j++) {
      var d = list[j];
      seen[d.id] = true;
      var row = rows[d.id] || (rows[d.id] = new DlRow(d));
      row.update(d);
      var expected = prev ? prev.nextSibling : dom.list.firstChild;
      if (expected !== row.node) dom.list.insertBefore(row.node, expected);
      prev = row.node;
    }
    for (var id in rows) {
      if (rows.hasOwnProperty(id) && !seen[id]) {
        if (rows[id].node.parentNode) rows[id].node.parentNode.removeChild(rows[id].node);
        delete rows[id];
      }
    }
    var empty = ZF.$('.empty-inline', dom.list);
    if (!list.length) {
      var msg = loadError ? T('Could not load server downloads: {0}', loadError) : (loaded ? T('No downloads yet. Paste a link above to download a file directly to the console.') : T('Loading\u2026'));
      if (!empty) dom.list.appendChild(el('div', { class: 'empty-inline', text: msg }));
      else empty.textContent = msg;
    } else if (empty) {
      dom.list.removeChild(empty);
    }
    ZF.emit('badge');
  }

  function activeCount() {
    var n = 0;
    for (var i = 0; i < downloads.length; i++) {
      var s = stateOf(downloads[i]);
      if (s === 'active' || s === 'paused' || s === 'queued') n++;
    }
    return n;
  }

  function refresh() {
    var dumpRequest = api.dumpStatus().then(renderDump, function () {});
    return api.downloadStatus().then(function (res) {
      downloads = (res && res.downloads) || [];
      loaded = true;
      loadError = null;
      render();
    }, function (e) {
      loadError = e.message;
      render();
    }).then(function () { return dumpRequest; });
  }

  function renderOrphans(scanning) {
    dom.orphanSection.hidden = !orphans.length && !scanning;
    dom.orphanCount.textContent = scanning ? T('Scanning storage\u2026') :
      ZF.plural(orphans.length, 'partial file');
    ZF.clear(dom.orphanList);
    for (var i = 0; i < orphans.length; i++) {
      (function (item) {
        var name = ZF.path.base(item.path).replace(/\.zftpd\.part$/, '');
        var folder = ZF.path.parent(item.path) || '/';
        var actions = el('div', { class: 'xfer-actions' }, [
          ZF.button({ icon: 'folder', aria: T('Show in Files'), title: T('Show in Files'),
            kind: 'ghost', size: 'sm', onclick: function () { ZF.files.reveal(item.path); } }),
          ZF.button({ icon: 'trash', aria: T('Delete partial file'), title: T('Delete partial file'),
            kind: 'ghost', size: 'sm', onclick: function () {
              ZF.confirm({ title: T('Delete partial download?'),
                message: T('Delete {0}? These saved bytes cannot be recovered.', item.path),
                confirmLabel: T('Delete partial file'), danger: true }).then(function (yes) {
                  if (!yes) return;
                  api.downloadOrphanDelete(item.path).then(function () {
                    ZF.toast(T('Partial file deleted'), { type: 'success' });
                    refreshOrphans();
                  }, ZF.toastError);
                });
            } })
        ]);
        dom.orphanList.appendChild(el('div', { class: 'xfer' }, [
          el('div', { class: 'xfer-icon' }, ZF.icon('download')),
          el('div', { class: 'xfer-main' }, [
            el('div', { class: 'xfer-top' }, [
              el('div', { class: 'xfer-name', text: name }),
              el('span', { class: 'status status-paused', text: T('Link missing') })
            ]),
            el('div', { class: 'xfer-sub', text: item.path }),
            el('div', { class: 'xfer-meta', text: T('{0} saved \u00b7 paste the original URL above and choose {1} to resume',
              ZF.bytes(item.size), folder) })
          ]), actions
        ]));
      })(orphans[i]);
    }
  }

  function refreshOrphans() {
    clearTimeout(orphanTimer);
    return api.downloadOrphans().then(function (res) {
      orphans = res.orphans || [];
      renderOrphans(!!res.scanning);
      if (visible) orphanTimer = setTimeout(refreshOrphans, res.scanning ? 2000 : 300000);
    }, function (err) {
      if (visible) orphanTimer = setTimeout(refreshOrphans, 30000);
      ZF.toastError(err);
    });
  }

  function schedule() {
    clearTimeout(timer);
    var delay = visible ? 1000 : (activeCount() ? 5000 : 0);
    if (!delay) return;
    timer = setTimeout(function () {
      if (document.hidden || !api.ready()) { schedule(); return; }
      refresh().then(schedule, schedule);
    }, delay);
  }

  /* ── Session jobs ───────────────────────────────────────────────────── */

  var jobList = new ZF.jobs.JobList(dom.jobsList, T('Uploads, copies, moves and extractions you start in Files appear here.'));

  function renderJobs() {
    var all = ZF.jobs.all().slice().reverse();
    jobList.sync(all);
    var running = 0, finished = 0;
    for (var i = 0; i < all.length; i++) { if (all[i].isFinished()) finished++; else running++; }
    dom.jobsCount.textContent = running ? T('{0} running', running) : (all.length ? ZF.plural(all.length, 'operation') : '');
    dom.jobsClear.hidden = !finished;
    ZF.emit('badge');
  }

  dom.jobsClear.addEventListener('click', function () { ZF.jobs.clearFinished(); });
  ZF.on('jobs', renderJobs);
  ZF.on('reconnected', function () { refresh().then(schedule); if (visible) refreshOrphans(); });

  ZF.views.transfers = {
    title: T('Transfers'),
    enter: function () {
      visible = true;
      renderDest();
      renderJobs();
      render();
      refresh().then(schedule, schedule);
      refreshOrphans();
    },
    leave: function () {
      visible = false;
      clearTimeout(orphanTimer);
      schedule();
    }
  };

  ZF.transfers = { activeCount: activeCount, refresh: function () { return refresh().then(schedule); } };

  renderDest();
  renderJobs();
})(ZF);

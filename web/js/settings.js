/* zftpd web — Settings view. Preferences live in localStorage. */
(function (ZF) {
  'use strict';

  var T = ZF.t;
  var el = ZF.el;
  var body = ZF.byId('settings-body');

  function section(title, rows, cls) {
    return el('section', { class: 'section' + (cls ? ' ' + cls : '') }, [
      el('div', { class: 'section-head' }, el('h2', { class: 'section-title', text: title })),
      el('div', { class: 'card settings-card' }, rows)
    ]);
  }

  function setting(title, desc, control, descClass) {
    var id = 'set-' + title.toLowerCase().replace(/[^a-z0-9]+/g, '-');
    var node = el('div', { class: 'setting' }, [
      el('div', { class: 'setting-text' }, [
        el('div', { class: 'setting-title', id: id, text: title }),
        desc ? el('div', { class: 'setting-desc' + (descClass ? ' ' + descClass : ''), text: desc }) : null
      ]),
      el('div', { class: 'setting-control' }, control)
    ]);
    if (control && control.className === 'seg') control.setAttribute('aria-labelledby', id);
    return node;
  }

  function segmented(key, options) {
    var box = el('div', { class: 'seg', role: 'group' });
    for (var i = 0; i < options.length; i++) {
      (function (o) {
        var on = ZF.settings[key] === o.value;
        box.appendChild(el('button', {
          type: 'button', class: on ? 'is-active' : '', text: o.label, 'aria-pressed': on ? 'true' : 'false',
          onclick: function () { ZF.setSetting(key, o.value); render(); }
        }));
      })(options[i]);
    }
    return box;
  }

  function languageSelect() {
    var select = el('select', { class: 'input', 'aria-label': T('Language') }, [
      el('option', { value: '', text: T('Automatic') }), el('option', { value: 'en', text: 'English' })
    ]);
    for (var code in ZF.languages) {
      if (ZF.languages.hasOwnProperty(code)) select.appendChild(el('option', { value: code, text: ZF.languages[code].name }));
    }
    select.value = ZF.settings.language;
    select.addEventListener('change', function () {
      ZF.setSetting('language', select.value);
      location.reload();
    });
    return select;
  }

  function toggle(key, label) {
    var input = el('input', {
      type: 'checkbox', checked: !!ZF.settings[key], 'aria-label': label,
      onchange: function () { ZF.setSetting(key, input.checked); }
    });
    return el('label', { class: 'switch' }, [input, el('span')]);
  }

  function pathButton(key, title) {
    var b = el('button', { type: 'button', class: 'btn path-btn setting-path', title: T('Change folder') }, [
      ZF.icon('folder'),
      el('span', { class: 'truncate', text: ZF.settings[key] || '/' })
    ]);
    b.addEventListener('click', function () {
      ZF.pickFolder({ title: title, start: ZF.settings[key] || '/', confirmLabel: T('Use this folder') }).then(function (p) {
        if (p) { ZF.setSetting(key, p); render(); }
      });
    });
    return b;
  }

  /* ── DNS filter ─────────────────────────────────────────────────────────
   * The filter runs in the daemon, so this switch mirrors /api/dns/status
   * instead of a local preference, and every flip is a POST that the payload
   * remembers across reinjections.
   */

  var dnsState = { known: false, running: false, enabled: true, resolver: false, masks: 0, exceptions: 0 };

  function loadDns() {
    fetch('/api/dns/status', { credentials: 'same-origin' }).then(function (r) {
      return r.json();
    }).then(function (j) {
      if (!j || j.ok !== true) return;
      var changed = !dnsState.known || dnsState.running !== !!j.running ||
        dnsState.enabled !== !!j.enabled || dnsState.resolver !== !!j.resolver;
      dnsState = {
        known: true, running: !!j.running, enabled: !!j.enabled, resolver: !!j.resolver,
        masks: j.masks || 0, exceptions: j.exceptions || 0
      };
      if (changed) render();
    }).catch(function () { /* Console unreachable: keep the last known state. */ });
  }

  function setDns(enable) {
    fetch(enable ? '/api/dns/enable' : '/api/dns/disable', {
      method: 'POST', credentials: 'same-origin',
      headers: { 'X-CSRF-Token': ZF.api.csrf() }
    }).then(function (r) {
      return r.json();
    }).then(function (j) {
      if (!j) return;
      ZF.toast(T(j.message) || (enable ? T('DNS filter enabled') : T('DNS filter disabled')),
        { type: j.ok ? 'success' : 'error' });
      loadDns();
    }).catch(function () {
      ZF.toast(T('Could not reach the console'), { type: 'error' });
      loadDns();
    });
  }

  function dnsSwitch() {
    var input = el('input', {
      type: 'checkbox', checked: !!dnsState.running, disabled: !!dnsState.resolver || !dnsState.known,
      'aria-label': T('Block Sony CDN (DNS)'),
      onchange: function () { setDns(input.checked); }
    });
    return el('label', { class: 'switch' }, [input, el('span')]);
  }

  function dnsStatusText() {
    if (!dnsState.known) return T('Checking…');
    if (dnsState.resolver) return T('another resolver already serves this console');
    if (!dnsState.running) return dnsState.enabled ? T('Not running — port 53 is busy or not available') : T('Disabled');
    return T('{0} Sony masks blackholed · {1} exceptions forwarded', dnsState.masks, dnsState.exceptions);
  }

  function shortcuts() {
    var list = [
      [T('Open item'), 'Enter'], [T('Parent folder'), T('Backspace or Alt+\u2191')], [T('Back / forward'), 'Alt+\u2190 / Alt+\u2192'],
      [T('Move selection'), '\u2191 \u2193, Home, End'], [T('Extend selection'), 'Shift+\u2191 \u2193, Shift+click'],
      [T('Toggle item'), T('Space or Ctrl+click')], [T('Select all'), 'Ctrl+A'], [T('Clear selection'), 'Esc'],
      [T('Rename'), 'F2'], [T('Delete'), 'Delete'], [T('Copy / cut / paste'), 'Ctrl+C / Ctrl+X / Ctrl+V'],
      [T('Filter this folder'), '/'], [T('Edit path'), 'Ctrl+L'], [T('Actions menu'), T('Shift+F10 or right-click')],
      [T('Jump to item'), T('Type its name')], [T('Collapse sidebar'), 'Ctrl+B']
    ];
    var dl = el('dl', { class: 'kv' });
    for (var i = 0; i < list.length; i++) {
      dl.appendChild(el('dt', { text: list[i][0] }));
      dl.appendChild(el('dd', null, el('span', { class: 'mono', text: list[i][1] })));
    }
    ZF.dialog({ title: T('Keyboard shortcuts'), size: 'md', content: dl, actions: [{ id: 'ok', label: T('Close'), kind: 'primary', submit: true }] });
  }

  function render() {
    ZF.clear(body);
    var info = ZF.api.info || {};
    loadDns();

    body.appendChild(section(T('Appearance'), [
      setting(T('Language'), T('Automatic follows your browser. The page reloads when you change it.'), languageSelect()),
      setting(T('Theme'), T('System follows your device setting.'), segmented('theme', [
        { value: 'system', label: T('System') }, { value: 'light', label: T('Light') }, { value: 'dark', label: T('Dark') }
      ])),
      setting(T('Density'), T('Compact fits more rows in the file list.'), segmented('density', [
        { value: 'comfortable', label: T('Comfortable') }, { value: 'compact', label: T('Compact') }
      ]))
    ]));

    body.appendChild(section(T('Files'), [
      setting(T('Show hidden files'), T('Items whose name starts with a dot.'), toggle('showHidden', T('Show hidden files'))),
      setting(T('Show system folders'), T('Console folders at the root, such as system and preinst. Changing them can make the console unusable.'),
        toggle('showProtected', T('Show system folders')), 'text-warning'),
      setting(T('Start folder'), T('The folder Files shows when you open zftpd.'), pathButton('startPath', T('Start folder')))
    ]));

    body.appendChild(section(T('Downloads'), [
      setting(T('Save downloads to'), T('Default folder for downloads started from a URL.'), pathButton('downloadDest', T('Save downloads to'))),
      setting(T('Decrypt protected files'), T('Console .self files download as the decrypted executable instead of the encrypted container. Other files are always sent untouched.'),
        toggle('decryptSelf', T('Decrypt protected files')))
    ], 'not-ps3'));

    var dnsRows = [
      setting(T('Block Sony CDN (DNS)'),
        T('Answers the Sony content-delivery names with 0.0.0.0 so the console stops downloading from them. Point this console\'s DNS server at this address to use it.'),
        dnsSwitch()),
      setting(T('Filter state'), dnsStatusText(), el('span', { class: 'mono', text: dnsState.running ? T('Active') : T('Off') }))
    ];
    body.appendChild(section(T('Network'), dnsRows, 'not-ps3'));

    body.appendChild(section(T('About'), [
      about(info),
      setting(T('Keyboard shortcuts'), T('Every shortcut available in Files.'),
        ZF.button({ label: T('Show shortcuts'), size: 'sm', onclick: shortcuts })),
      setting(T('Reset preferences'), T('Restores the defaults on this page and removes your Places.'),
        ZF.button({
          label: T('Reset'), size: 'sm', cls: 'btn-danger-text', onclick: function () {
            ZF.confirm({ title: T('Reset preferences?'), message: T('Language, theme, file options, folders and Places go back to their defaults.'), confirmLabel: T('Reset'), danger: true })
              .then(function (ok) {
                if (!ok) return;
                var translated = !!ZF.settings.language;
                ZF.resetSettings();
                if (translated) { location.reload(); return; }
                render();
                ZF.toast(T('Preferences reset'), { type: 'success' });
              });
          }
        }))
    ]));

    body.appendChild(credits());
  }

  /* ── About and credits ──────────────────────────────────────────────── */

  var REPO = 'https://github.com/seregonwar/zftpd';
  var DONATE = 'https://www.seregonwar.com/donations';

  function extLink(href, icon, label, cls) {
    return el('a', { class: 'btn btn-sm' + (cls ? ' ' + cls : ''), href: href, target: '_blank', rel: 'noopener noreferrer' }, [
      ZF.icon(icon), el('span', { text: label })
    ]);
  }

  function iconLink(href, icon, label) {
    return el('a', { class: 'btn btn-sm btn-icon', href: href, target: '_blank', rel: 'noopener noreferrer', title: label, 'aria-label': label }, ZF.icon(icon));
  }

  function about(info) {
    return el('div', { class: 'about' }, [
      el('img', { class: 'about-mark', src: 'img/zftpd-mark.png', width: '48', height: '48', alt: '' }),
      el('div', { class: 'about-text' }, [
        el('div', { class: 'about-name' }, [
          el('span', { text: 'zftpd' }),
          info.version ? el('span', { class: 'about-version', text: 'v' + info.version }) : null
        ]),
        el('div', { class: 'about-tagline', text: T('Zero-copy FTP daemon for PS4, PS5, Linux and macOS.') })
      ]),
      el('div', { class: 'about-links' }, [
        extLink(REPO, 'github', T('Source code')),
        extLink(REPO + '/issues', 'issue', T('Report an issue'))
      ])
    ]);
  }

  function person(o) {
    var avatar = el('div', { class: 'avatar', 'aria-hidden': 'true' },
      o.photo ? el('img', { src: o.photo, width: '48', height: '48', alt: '' }) : el('span', { text: o.initials }));
    return el('div', { class: 'person' }, [
      avatar,
      el('div', { class: 'person-main' }, [
        el('div', { class: 'person-name', text: o.name }),
        el('div', { class: 'person-role', text: o.role })
      ]),
      o.links ? el('div', { class: 'person-links' }, o.links) : null
    ]);
  }

  function thanks(name, what) {
    return el('li', null, [
      el('span', { class: 'thanks-name', text: name }),
      el('span', { class: 'thanks-what', text: what })
    ]);
  }

  function credits() {
    return el('section', { class: 'section' }, [
      el('div', { class: 'section-head' }, el('h2', { class: 'section-title', text: T('Credits') })),
      el('div', { class: 'card' }, [
        person({
          photo: 'img/seregonwar.jpg', name: 'SeregonWar', role: T('Creator and maintainer'),
          links: [
            iconLink('https://github.com/seregonwar', 'github', T('SeregonWar on GitHub')),
            iconLink('https://x.com/SeregonWar', 'brand-x', T('SeregonWar on X')),
            extLink(DONATE, 'heart', T('Donate'))
          ]
        }),
        person({ initials: 'MC', name: 'M///Class', role: T('Tester') })
      ]),
      el('div', { class: 'section-head section-head-sub' }, el('h3', { class: 'section-title', text: T('Acknowledgements') })),
      el('div', { class: 'card' }, [
        el('ul', { class: 'thanks' }, [
          thanks('hippie68', T('PS4 FTP reference implementation')),
          thanks('John T\u00f6rnblom', T('PS5 payload framework')),
          thanks('Drakmor', T('Inspiration for the CPFR, CPTO and COPY implementation')),
          thanks('PlayStation homebrew community', T('Testing and feedback'))
        ]),
        el('div', { class: 'credits-foot' }, [
          el('span', { text: T('Everyone who reported issues or contributed code.') }),
          el('a', { href: REPO + '/graphs/contributors', target: '_blank', rel: 'noopener noreferrer', text: T('All contributors') })
        ])
      ]),
      el('p', { class: 'section-note', text: T('zftpd is released under the MIT License. \u00a9 2026 Seregon.') })
    ]);
  }

  ZF.on('status', function () { if (!ZF.byId('view-settings').hidden) render(); });

  ZF.views.settings = {
    title: T('Settings'),
    enter: render,
    leave: function () {}
  };
  ZF.showShortcuts = shortcuts;
})(ZF);

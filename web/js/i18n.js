/* zftpd web — languages. The English sentence is the key: a sentence missing
 * from web/js/lang/<code>.js stays in English.
 * ES5 only: the PS4/PS5 browser does not support ES2015 syntax.
 */
var ZF = window.ZF || {};
window.ZF = ZF;
ZF.languages = ZF.languages || {};

(function (ZF) {
  'use strict';

  /** 'it-CH' finds 'it' and 'pt-PT' finds 'pt-BR'; null when unknown. */
  function match(tag) {
    tag = String(tag || '').toLowerCase();
    var base = tag.split('-')[0];
    if (base === 'en') return 'en';
    var similar = null;
    for (var code in ZF.languages) {
      if (!ZF.languages.hasOwnProperty(code)) continue;
      if (code.toLowerCase() === tag) return code;
      if (code.split('-')[0] === base) similar = code;
    }
    return similar;
  }

  function choose() {
    var wanted = [];
    try { wanted.push(JSON.parse(localStorage.getItem('zftpd.settings') || '{}').language); } catch (e) { /* use the browser's */ }
    wanted = wanted.concat(navigator.languages || [], navigator.language || []);
    for (var i = 0; i < wanted.length; i++) {
      var found = match(wanted[i]);
      if (found) return found;
    }
    return 'en';
  }

  ZF.language = choose();
  var chosen = ZF.languages[ZF.language] || {};
  var words = chosen.words || {};
  ZF.decimal = chosen.decimal || '.';

  /** ZF.t('{0} of {1}', 3, 10) -> '3 di 10' */
  ZF.t = function (text) {
    if (!text) return '';
    var args = arguments;
    var out = words.hasOwnProperty(text) ? words[text] : text;
    if (args.length < 2) return out;
    return out.replace(/\{(\d)\}/g, function (all, n) { return args[+n + 1]; });
  };

  /* The sentences written in index.html. */
  function translatePage() {
    var walker = document.createTreeWalker(document.body, NodeFilter.SHOW_TEXT, null, false);
    var node, text;
    while ((node = walker.nextNode())) {
      text = node.nodeValue.trim();
      if (words.hasOwnProperty(text)) node.nodeValue = node.nodeValue.replace(text, function () { return words[text]; });
    }
    var names = ['title', 'aria-label', 'placeholder'];
    for (var i = 0; i < names.length; i++) {
      var list = document.querySelectorAll('[' + names[i] + ']');
      for (var j = 0; j < list.length; j++) list[j].setAttribute(names[i], ZF.t(list[j].getAttribute(names[i])));
    }
  }

  document.documentElement.lang = ZF.language;
  if (chosen.words) translatePage();
})(ZF);

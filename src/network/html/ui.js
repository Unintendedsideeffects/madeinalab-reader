(function () {
  function uiEsc(s) {
    return String(s == null ? '' : s)
      .replace(/&/g, '&amp;')
      .replace(/</g, '&lt;')
      .replace(/>/g, '&gt;')
      .replace(/"/g, '&quot;')
      .replace(/'/g, '&#39;');
  }

  function uiFmtBytes(b) {
    var n = Number(b) || 0;
    if (n <= 0) return '0 B';
    var u = ['B', 'KB', 'MB', 'GB'];
    var i = Math.min(u.length - 1, Math.floor(Math.log(n) / Math.log(1024)));
    return (i === 0 ? n : (n / Math.pow(1024, i)).toFixed(1)) + ' ' + u[i];
  }

  function uiMsg(elOrId, text, isErr) {
    var el = typeof elOrId === 'string' ? document.getElementById(elOrId) : elOrId;
    if (!el) return;
    if (!text) {
      el.className = 'msg';
      el.textContent = '';
      return;
    }
    el.textContent = text;
    el.className = 'msg show ' + (isErr ? 'err' : 'ok');
  }

  var dialogQueue = Promise.resolve();

  function ensureDialog() {
    var d = document.getElementById('webMessageDialog');
    if (d) return d;
    d = document.createElement('dialog');
    d.id = 'webMessageDialog';
    d.className = 'web-dialog';
    d.setAttribute('aria-labelledby', 'webDialogTitle');
    d.setAttribute('aria-describedby', 'webDialogMessage');
    d.innerHTML =
      '<form method="dialog">' +
        '<h2 id="webDialogTitle"></h2>' +
        '<p id="webDialogMessage"></p>' +
        '<input type="text" id="webDialogInput" style="display:none;" />' +
        '<div class="web-dialog-actions">' +
          '<button id="webDialogCancel" class="btn" value="cancel" type="button">Cancel</button>' +
          '<button id="webDialogConfirm" class="btn btn-primary" value="confirm" type="submit">OK</button>' +
        '</div>' +
      '</form>';
    document.body.appendChild(d);
    var cancelBtn = document.getElementById('webDialogCancel');
    var clickTarget = null;
    var record = function (e) { clickTarget = e.target; };
    d.addEventListener('pointerdown', record);
    d.addEventListener('mousedown', record);
    d.addEventListener('click', function (e) {
      var r = d.getBoundingClientRect();
      var outside = e.clientX < r.left || e.clientX > r.right || e.clientY < r.top || e.clientY > r.bottom;
      var ok = clickTarget === d && e.target === d && outside;
      clickTarget = null;
      if (ok) d.close('cancel');
    });
    d.addEventListener('close', function () { clickTarget = null; });
    if (cancelBtn) cancelBtn.addEventListener('click', function () { d.close('cancel'); });
    return d;
  }

  function showWebDialog(title, message, options) {
    var isConfirm = typeof options === 'object' ? !!options.confirm : !!options;
    var isPrompt = typeof options === 'object' ? !!options.prompt : false;
    var isPassword = typeof options === 'object' ? !!options.password : false;
    var defaultVal = typeof options === 'object' && options.defaultValue !== undefined ? String(options.defaultValue) : '';
    var d = ensureDialog();
    if (!d || typeof d.showModal !== 'function') {
      if (isPrompt) return Promise.resolve(window.prompt(message, defaultVal));
      return Promise.resolve(isConfirm ? window.confirm(message) : (window.alert(message), true));
    }
    var res = dialogQueue.then(function () {
      return new Promise(function (resolve) {
        var tEl = document.getElementById('webDialogTitle');
        var mEl = document.getElementById('webDialogMessage');
        var cEl = document.getElementById('webDialogCancel');
        var iEl = document.getElementById('webDialogInput');
        tEl.textContent = title || 'Notice';
        mEl.textContent = message == null ? '' : String(message);
        cEl.style.display = (isConfirm || isPrompt) ? '' : 'none';
        iEl.style.display = isPrompt ? '' : 'none';
        iEl.type = isPassword ? 'password' : 'text';
        iEl.autocomplete = isPassword ? 'new-password' : 'off';
        iEl.value = isPrompt ? defaultVal : '';
        d.returnValue = '';
        d.addEventListener('close', function () {
          if (isPrompt) resolve(d.returnValue === 'confirm' ? iEl.value : null);
          else resolve(d.returnValue === 'confirm');
        }, { once: true });
        d.showModal();
        if (isPrompt) { iEl.focus(); iEl.select(); }
      });
    });
    dialogQueue = res.then(function () {}, function () {});
    return res;
  }

  window.uiEsc = uiEsc;
  window.escapeHtml = uiEsc;
  window.uiFmtBytes = uiFmtBytes;
  window.uiMsg = uiMsg;
  window.showWebDialog = showWebDialog;
  window.showWebAlert = function (msg, title) { return showWebDialog(title || 'Notice', msg, false).then(function () {}); };
  window.showWebConfirm = function (msg, title) { return showWebDialog(title || 'Confirm action', msg, true); };
  window.showWebPrompt = function (msg, defVal, opts) {
    var dv = defVal, o = opts;
    if (typeof defVal === 'object' && defVal !== null && opts === undefined) { o = defVal; dv = ''; }
    o = typeof o === 'object' && o !== null ? o : {};
    return showWebDialog((typeof opts === 'string' ? opts : o.title) || 'Prompt', msg, {
      prompt: true,
      defaultValue: dv || '',
      password: o.password === true
    });
  };
})();

var UI_ICONS = {
  folder: 'M3 6h6l2 2h10v11H3z',
  file: 'M6 3h8l4 4v14H6zM14 3v4h4',
  book: 'M12 6C10 4.5 7 4 3 4v14c4 0 7 .5 9 2 2-1.5 5-2 9-2V4c-4 0-7 .5-9 2zM12 6v14',
  move: 'M3 12h13M12 7l5 5-5 5M20 4v16',
  rename: 'M4 20h4L19 9l-4-4L4 16zM14 6l4 4',
  del: 'M4 7h16M9 7V4h6v3M6 7l1 13h10l1-13M10 11v6M14 11v6',
  up: 'M12 19V5M6 11l6-6 6 6',
  down: 'M12 5v14M6 13l6 6 6-6',
  plus: 'M12 5v14M5 12h14'
};
function uiIcon(name) {
  return '<svg class="ic" viewBox="0 0 24 24" aria-hidden="true"><path d="' + UI_ICONS[name] + '"/></svg>';
}

(function defineDialogLifecycle(app) {
  const { el } = app.utils.dom;
  let host = null;

  function close() {
    $$('.dialog', host).forEach((dialog) => { dialog.hidden = true; });
    $('dialogBackdrop').hidden = true;
    document.body.style.overflow = '';
  }

  app.ui.dialog = {
    mount() {
      host = el('div', { id: 'dialogHost' });
      document.body.append(
        el('div', { id: 'dialogBackdrop', className: 'dialog-backdrop', props: { hidden: true } }),
        host
      );
    },

    add(dialog) {
      host.append(dialog);
      return dialog;
    },

    open(id) {
      close();
      const dialog = $(id);
      $('dialogBackdrop').hidden = false;
      dialog.hidden = false;
      document.body.style.overflow = 'hidden';
      const target = dialog.dataset.initialFocus
        ? $(dialog.dataset.initialFocus)
        : dialog.querySelector('input, button');
      if (target) window.setTimeout(() => target.focus(), 0);
    },

    close
  };
})(window.DeviceConsole);

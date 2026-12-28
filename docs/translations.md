# Translations

zftpd is written in English and translated into Brazilian Portuguese and Italian.

- **Web page:** uses the language of the browser. Choose another in *Settings → Appearance → Language*.
- **PS3 screen:** uses the language set on the console.
- Notifications on the console and logs are in English.

## Correct a translation

Each language of the web page is one file in [`web/js/lang`](../web/js/lang), with one sentence per line:

```js
'Delete “{0}”?': 'Eliminare “{0}”?',
```

Change the text on the right and leave the English on the left as it is. Keep every `{0}`, `{1}`…: zftpd puts names and numbers there. They can move within the sentence.

The sentences of the PS3 screen are the `ps3_text("English", "Portuguese", "Italian")` calls in [`ps3_ui.c`](../src/platform/ps3/ps3_ui.c) and [`main.c`](../src/app/main.c). The font has the letters of Western European languages (up to `ÿ`).

## Add a language

1. Copy `web/js/lang/it.js` to a file named after the language code, such as `es.js` or `fr.js`.
2. In the new file, change the code, the `name` shown in Settings, the `decimal` separator and the sentences.
3. Load it in [`web/index.html`](../web/index.html), next to the other `js/lang` files.
4. Run the check, which reports missing sentences and lost markers:

   ```bash
   python3 tests/check_languages.py
   ```

A sentence without a translation is shown in English. Use only ES5 JavaScript: the PS4 and PS5 browsers do not read newer syntax.

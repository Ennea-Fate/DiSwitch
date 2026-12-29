# Translating DiSwitch

| Language | Code | Catalog |
|---|---|---|
| English | `en` | Source text and fallback |
| Русский | `ru` | [Qt Linguist catalog](../i18n/diswitch_ru.ts) |

Both desktop applications use the same `DiSwitch` Qt translation context.
Qt loads the matching embedded catalog on startup. Exit the running instance
first. To override the OS language for one session:

```powershell
$env:DISWITCH_LANG = 'ru'
.\windows\dist\DiSwitch\DiSwitch.exe --settings
```

```bash
DISWITCH_LANG=en diswitch --settings
```

## Contribute a translation

1. Install Qt Linguist tools. From the repository root, run the command below,
   substituting your locale for `de`. On Fedora the tools may be in
   `/usr/lib64/qt6/bin`. Use the same command to refresh an existing catalog.

   ```sh
   lupdate windows/main.cpp linux/main.cpp linux/logic.cpp linux/ddcutil.cpp -locations none -no-obsolete -source-language en -target-language de -ts i18n/diswitch_de.ts
   ```

2. Translate the TS file with Qt Linguist. Preserve `%1`, input codes and
   command flags. Mark all entries finished. Add the language to this table.
3. Stage the catalog and run `python tools/check.py`. Both builds discover
   `i18n/diswitch_*.ts` automatically. Rebuild, test the tray menu, settings,
   shortcut capture, errors and Linux `--help`. Check long labels at high DPI.

Use `QCoreApplication::translate("DiSwitch", "English source text")` with
literal strings for new messages. Keep machine-readable keys and IPC commands
unchanged. Linux desktop metadata (`Comment[xx]`, `Keywords[xx]`), the shell
installer and Inno Setup messages are separate from the Qt catalog.

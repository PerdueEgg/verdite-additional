# Echo Night #1

`./build.sh echo-night` builds `EchoNight.exe`. It plays Echo Night #1 from the player's own `.iso` of Adventure Player (Japan, `ULJS-00011`).

The English text comes from a translation workbook in `.ods` format (`src/translation.cpp`). The program looks for `Echo_Night_Retranslation_v2.ods` or `Echo_Night_Retranslation.ods` beside itself, in the folder above, and in a folder `workbooks` next to or above that. `Workbook=` in `settings.ini` names another file.

F1 opens the settings, with the same picture options as King's Field Additional.

F2 switches between Japanese and English. Every change to English reads the workbook again, so saved edits show without a restart.

Every sheet with the columns `Key` and `Mod EN` is read. The key says where the text is: `common#012`, `scene/027#003`, `command#01`, `item#190`, `map/008`. Position, colors and bold are taken from the original text.

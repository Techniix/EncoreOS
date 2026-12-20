# EncoreOS in other languages

Owner request (2026-12-19): EncoreOS should work with Mac OS 9 discs in
other languages and for people whose PC is set up in another language.

## Where language matters

| Part | Today | Plan |
|---|---|---|
| Mac OS itself | Whatever the person's disc is: Apple localised Mac OS 9 widely (German, French, Japanese, ...). EncoreOS installs from that disc unchanged | Nothing to do |
| First start (driving Apple's installer) | English discs are driven by reading the screen (Tesseract, English phrases). Discs in other languages are recognised by the System's region code (`macdisc`, `'vers'` resource) and left to the person with an explanation (2026-12-20) | Phrase tables per language, checked against each localised installer, with Tesseract's language packs in the image |
| EncoreOS Setup, alerts, control panels, Mac apps | English | Strings out of the code: a `.strings`-like table per language for the C programs (Setup, session alerts) and `STR#` resources for the Mac programs, chosen from the PC's language (Setup) and the Mac's region (`Gestalt('regn')`) |
| Text from the PC (names of networks, files, apps) | UTF-8 converted to Mac OS Roman | Convert to the system script's encoding with Apple's Text Encoding Converter when Mac OS is not Roman (Japanese, Chinese, Korean, Cyrillic, Central European...) |
| Keyboard | The PC's keys reach Mac OS by position (USB usage / scancode to Mac key code), so any Mac keyboard layout works; the layout is chosen in Mac OS's Keyboard control panel (localised discs default to their own) | Setup asks for the keyboard and sets Mac OS's layout through the Bridge on the first start |
| Linux apps | From the region of the installed Mac OS (recorded at install, `encoreos.maclocale`): LANG, the Debian locale and Flatpak's translation languages (2026-12-20) | Follow later changes in the Text control panel (rule 10) |
| Fonts | Fira Sans (Latin, Greek, Cyrillic) in Setup and the boot chooser | Noto Sans CJK for Setup when the PC's language needs it |

## Region codes seen on discs

0 US, 1 France, 2 Britain, 3 Germany, 4 Italy, 5 Netherlands, 7 Sweden,
8 Spain, 9 Denmark, 10 Portugal, 11 French Canada, 12 Norway, 14 Japan,
15 Australia, 17 Finland, 19 Switzerland (German), 33 Korea, 52 China
(simplified), 53 Taiwan. English (driven today): 0, 2, 15.

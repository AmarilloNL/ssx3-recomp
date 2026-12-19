# Nunito (F1 settings menu)

Nunito, Copyright 2014 The Nunito Project Authors
(https://github.com/googlefonts/nunito), SIL Open Font License 1.1 (OFL.txt).
No Reserved Font Name is declared.

The two files here are static instances of `ofl/nunito/Nunito[wght].ttf` from
https://github.com/google/fonts, made with fontTools: weight 600 (SemiBold)
and 800 (ExtraBold), cut down to Basic Latin, Latin-1 and a few punctuation
marks (bullet, dashes, quotes, ellipsis). They are compiled into ssx3.exe
(CMakeLists.txt turns them into byte arrays); the builder puts OFL.txt next
to the game as licenses/Nunito-OFL.txt.

`setup/` holds the same two files with hinting added by ttfautohint 1.8.4
(ttfautohint-py 0.6.1, default settings plus Windows compatibility; ExtraBold
also with --no-info, as two virus scanners flagged the first build of it), for the
setup program (installer\build-installer.ps1 embeds them): Windows draws the
setup's small text with them, and unhinted it comes out blurry. The game's
menu draws its own text and keeps the unhinted files.

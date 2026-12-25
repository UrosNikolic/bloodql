# TEXT-04 Fonts of this computer

**Steps.** On the page Text and size choose a font for code and data and one for everything else, among them wide, narrow and bold ones. Search for one. Go back to IBM Plex. Start the app again. Write the name of a font that is not there into the settings, and let an agent set `code_font`. Remove the font from the computer and start.

**Expected.** The window wears the font at once and nothing is cut or moves, since the copy it uses has the widths and heights the window was made for. Only fonts whose letters are equally wide are offered for code. A font that is not there is refused with the reason and the one before stays. After a start the font is there from the first picture.

**Checked by.** `app/lettering.blood`, `tools/measure.py`

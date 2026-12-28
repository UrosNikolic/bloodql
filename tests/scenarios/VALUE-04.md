# VALUE-04 the bar beside a long value

**Steps.** Open a value of 400 lines, go to its end, and drag the bar to both ends. Then open a value of two words, edit it and add lines with Shift Return until they no longer fit.

**Expected.** The bar stands at the lower end when the last line is on screen, and dragging reaches both ends exactly. A value that fits has no bar and a small window. When the lines outgrow it, the window grows once to its full height and stays there.

**Checked by.** `app/value.blood`

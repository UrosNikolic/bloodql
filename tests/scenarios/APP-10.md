# APP-10 Motion follows the computer, or is on, or is off

**Steps.** Leave Smooth motion at Like the computer. Ask the computer for less motion while BloodQL runs, open Settings, and take it back. Open BloodQL on a computer that asks for less motion. Choose On there, and Off on one that does not ask.

**Expected.** Like the computer is the usual choice and follows at once, without a restart. Off never draws a picture in between. An agent reads and changes it as `motion`, with system, on or off. A settings file from an earlier version keeps what was chosen in it.

**Checked by.** `less_motion` in `tools/measure.py` and `app/settings.blood`. On a Mac the choice is Reduce motion in the Accessibility settings, which is tried by hand.

# NEWS-02 The page for notifications listens on while another page is open

**Steps.** On the Server page choose Notifications, type a channel and press Enter. Send from another program, look at the list, open one, go to the data and send again. Come back, send one from the page, and stop listening.

**Expected.** The newest stands on top with its time. What came meanwhile is there. JSON is laid out when it is open. Nothing comes after listening stopped, and the page says how to begin again.

**Checked by.** `tools/measure.py`, server_care

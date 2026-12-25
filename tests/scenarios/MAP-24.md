# MAP-24 Links to different columns do not lie on each other

**Steps.** Open a diagram where one link goes level at the height where another one comes in, such as products and orders that both lead to order_items.

**Expected.** Each link can be followed from its column to its column. Only links to the same column come together.

**Why it exists.** The link from products ran into the one from orders, and seemed to lead to order_id.

**Checked by.** `app/lanes.blood`

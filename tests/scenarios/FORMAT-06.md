# FORMAT-06 Only a type or a name that is clear gets a format by itself

**Steps.** Look at columns such as `binary(16)`, `owner_uuid bytea`, `photo bytea`, `hash binary(32)`, `created_at bigint` and `price integer`.

**Expected.** Only the first two are a UUID without anybody choosing it. Numbers never become money or a time by themselves, except the times of Convex (FORMAT-14).

**Checked by.** `app/formats.blood`

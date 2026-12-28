// Rows on their way from one database into another. One session writes them and another one reads them, and they
// meet here instead of in a file, so nothing of what they hold is left on the disk.
#pragma once
#include <stdbool.h>
#include <stdint.h>
#include <stddef.h>

// A path such as `cross:7` stands for one of these.
bool is_cross(const char *path);
// Makes one and returns its number, or zero.
uint64_t bql_cross(uint32_t twice, const uint8_t *folder, size_t folder_len);
// Ends both sides of one that was never used.
void bql_cross_drop(uint64_t id);
// The end that is written to. The caller hands it back with `cross_wrote`, which closes it.
int cross_write(const char *path);
// Nothing more will be written. `why` says what went wrong, or is null when everything is there. A second call does nothing.
void cross_wrote(const char *path, const char *why);
// Something that the reading side should know before the first row, which takes over the text, and a copy of it for that side or null.
void cross_tell(const char *path, char *text);
char *cross_told(const char *path);
// The end that is read from, which the caller closes. Where the rows are read twice, this waits until all of them are there.
int cross_read(const char *path);
// Whether everything came through, once the end was read. Otherwise `why` gets the reason.
bool cross_whole(const char *path, char *why, size_t room);
// Nothing more will be read, so whoever still writes can stop.
void cross_done(const char *path);

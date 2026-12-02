/* Unpacking the data parts uploaded next to the app's data folder. */
#ifndef UNZIP_H_
#define UNZIP_H_
/* unpacks scpcb-Vita-data.zip (the release's, in the game's folder or the one above it) and every dataN.zip in the
 * game's folder, then deletes them; returns files written */
int unzip_pending(void (*progress)(const char *name, int done, int total));
#endif

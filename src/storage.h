#ifndef STORAGE_H
#define STORAGE_H

extern bool storageReady; // False when the file system does not work: the clock then runs without images

void storageInit();
void clearImageDirectory();

#endif

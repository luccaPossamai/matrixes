#ifndef ZIP_H
#define ZIP_H

#include <stddef.h>

typedef struct Zip Zip;

/*
 * Creates a new ZIP archive.
 * Returns NULL on failure.
 */
Zip* zipOpen(const char* filename);

/*
 * Adds a file to the archive without compression.
 *
 * name: name of the file inside the ZIP
 * data: file contents
 * size: size of data in bytes
 *
 * Returns 0 on success, -1 on failure.
 */
int zipAddMemory(Zip* zip, const char* name, const void* data, size_t size);

/*
 * Finalizes and closes the ZIP archive.
 *
 * Returns 0 on success, -1 on failure.
 */
int zipClose(Zip* zip);


int zipAddFile(Zip* zip, const char* name, const char* filename);
#endif

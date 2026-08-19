#include "zip.h"

#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#define ZIP_LOCAL_FILE_HEADER 0x04034b50
#define ZIP_CENTRAL_FILE_HEADER 0x02014b50
#define ZIP_END_OF_CENTRAL_DIR 0x06054b50

#define ZIP_VERSION 20
#define ZIP_METHOD_STORE 0

typedef struct {
    char* name;

    uint32_t crc;
    uint32_t size;
    uint32_t offset;
} ZipEntry;

struct Zip {
    FILE* file;

    ZipEntry* entries;
    size_t count;
    size_t capacity;
};

/* ---------------------------------------------------------
 * Little-endian writing
 * --------------------------------------------------------- */

static int writeU16(FILE* file, uint16_t value) {
    unsigned char buffer[2];

    buffer[0] = (unsigned char)(value & 0xff);
    buffer[1] = (unsigned char)((value >> 8) & 0xff);

    return fwrite(buffer, 1, 2, file) == 2 ? 0 : -1;
}

static int writeU32(FILE* file, uint32_t value) {
    unsigned char buffer[4];

    buffer[0] = (unsigned char)(value & 0xff);
    buffer[1] = (unsigned char)((value >> 8) & 0xff);
    buffer[2] = (unsigned char)((value >> 16) & 0xff);
    buffer[3] = (unsigned char)((value >> 24) & 0xff);

    return fwrite(buffer, 1, 4, file) == 4 ? 0 : -1;
}

/* ---------------------------------------------------------
 * CRC-32
 * --------------------------------------------------------- */

static uint32_t crcTable[256];
static int crcInitialized = 0;

static void initCRC32(void) {
    for (uint32_t i = 0; i < 256; i++) {
        uint32_t crc = i;

        for (int j = 0; j < 8; j++) {
            if (crc & 1)
                crc = (crc >> 1) ^ 0xedb88320;
            else
                crc >>= 1;
        }

        crcTable[i] = crc;
    }

    crcInitialized = 1;
}

static uint32_t crc32(const void* data, size_t size) {
    if (!crcInitialized)
        initCRC32();

    const unsigned char* bytes = data;
    uint32_t crc = 0xffffffff;

    for (size_t i = 0; i < size; i++)
        crc = crcTable[(crc ^ bytes[i]) & 0xff] ^ (crc >> 8);

    return crc ^ 0xffffffff;
}

/* ---------------------------------------------------------
 * ZIP
 * --------------------------------------------------------- */

Zip* zipOpen(const char* filename) {
    Zip* zip = malloc(sizeof(*zip));

    if (zip == NULL)
        return NULL;

    zip->file = fopen(filename, "wb");

    if (zip->file == NULL) {
        free(zip);
        return NULL;
    }

    zip->entries = NULL;
    zip->count = 0;
    zip->capacity = 0;

    return zip;
}

static int addEntry(Zip* zip, const char* name) {
    if (zip->count == zip->capacity) {

        size_t newCapacity = zip->capacity == 0 ? 16 : zip->capacity * 2;

        ZipEntry* newEntries = realloc(zip->entries, newCapacity * sizeof(*newEntries));

        if (newEntries == NULL)
            return -1;

        zip->entries = newEntries;
        zip->capacity = newCapacity;
    }

    ZipEntry* entry = &zip->entries[zip->count];

    entry->name = malloc(strlen(name) + 1);

    if (entry->name == NULL)
        return -1;

    strcpy(entry->name, name);

    zip->count++;

    return 0;
}

int zipAddMemory(Zip* zip, const char* name, const void* data, size_t size) {
    if (zip == NULL || name == NULL || data == NULL)
        return -1;

    /*
     * This minimal implementation uses classic ZIP32.
     */
    if (size > UINT32_MAX)
        return -1;

    size_t nameLength = strlen(name);

    if (nameLength > UINT16_MAX)
        return -1;

    /*
     * We also need the file offset to fit in ZIP32.
     */
    long position = ftell(zip->file);

    if (position < 0 || (uint64_t)position > UINT32_MAX)
        return -1;

    uint32_t crc = crc32(data, size);

    if (addEntry(zip, name) != 0)
        return -1;

    ZipEntry* entry = &zip->entries[zip->count - 1];

    entry->crc = crc;
    entry->size = (uint32_t)size;
    entry->offset = (uint32_t)position;

    /*
     * Local file header
     *
     * signature
     * version needed
     * flags
     * compression method
     * modification time
     * modification date
     * CRC32
     * compressed size
     * uncompressed size
     * filename length
     * extra field length
     */

    if (writeU32(zip->file, ZIP_LOCAL_FILE_HEADER) || writeU16(zip->file, ZIP_VERSION) ||
        writeU16(zip->file, 0) || writeU16(zip->file, ZIP_METHOD_STORE) || writeU16(zip->file, 0) ||
        writeU16(zip->file, 0) || writeU32(zip->file, crc) || writeU32(zip->file, (uint32_t)size) ||
        writeU32(zip->file, (uint32_t)size) || writeU16(zip->file, (uint16_t)nameLength) ||
        writeU16(zip->file, 0)) {

        return -1;
    }

    if (fwrite(name, 1, nameLength, zip->file) != nameLength)
        return -1;

    if (fwrite(data, 1, size, zip->file) != size)
        return -1;

    return 0;
}

int zipClose(Zip* zip) {
    if (zip == NULL)
        return -1;

    /*
     * Position where the central directory starts.
     */
    long centralDirectoryPosition = ftell(zip->file);

    if (centralDirectoryPosition < 0 || (uint64_t)centralDirectoryPosition > UINT32_MAX) {

        fclose(zip->file);
        free(zip);
        return -1;
    }

    /*
     * Write central directory.
     */
    for (size_t i = 0; i < zip->count; i++) {

        ZipEntry* entry = &zip->entries[i];

        size_t nameLength = strlen(entry->name);

        if (writeU32(zip->file, ZIP_CENTRAL_FILE_HEADER) || writeU16(zip->file, ZIP_VERSION) ||
            writeU16(zip->file, ZIP_VERSION) || writeU16(zip->file, 0) ||
            writeU16(zip->file, ZIP_METHOD_STORE) || writeU16(zip->file, 0) ||
            writeU16(zip->file, 0) || writeU32(zip->file, entry->crc) ||
            writeU32(zip->file, entry->size) || writeU32(zip->file, entry->size) ||
            writeU16(zip->file, (uint16_t)nameLength) || writeU16(zip->file, 0) ||
            writeU16(zip->file, 0) || writeU16(zip->file, 0) || writeU16(zip->file, 0) ||
            writeU32(zip->file, 0) || writeU32(zip->file, entry->offset)) {

            fclose(zip->file);
            free(zip);
            return -1;
        }

        if (fwrite(entry->name, 1, nameLength, zip->file) != nameLength) {

            fclose(zip->file);
            free(zip);
            return -1;
        }
    }

    /*
     * Size of central directory.
     */
    long endPosition = ftell(zip->file);

    if (endPosition < 0 || (uint64_t)endPosition > UINT32_MAX) {

        fclose(zip->file);
        free(zip);
        return -1;
    }

    uint32_t centralDirectorySize =
        (uint32_t)((uint64_t)endPosition - (uint64_t)centralDirectoryPosition);

    /*
     * End of central directory record.
     */
    if (writeU32(zip->file, ZIP_END_OF_CENTRAL_DIR) || writeU16(zip->file, 0) ||
        writeU16(zip->file, 0) || writeU16(zip->file, (uint16_t)zip->count) ||
        writeU16(zip->file, (uint16_t)zip->count) || writeU32(zip->file, centralDirectorySize) ||
        writeU32(zip->file, (uint32_t)centralDirectoryPosition) || writeU16(zip->file, 0)) {

        fclose(zip->file);
        free(zip);
        return -1;
    }

    int result = fclose(zip->file);

    for (size_t i = 0; i < zip->count; i++)
        free(zip->entries[i].name);

    free(zip->entries);
    free(zip);

    return result == 0 ? 0 : -1;
}

int zipAddFile(Zip* zip, const char* name, const char* filename) {
    FILE* file = fopen(filename, "rb");

    if (file == NULL)
        return -1;

    /* Descobre o tamanho do arquivo */
    if (fseek(file, 0, SEEK_END) != 0) {
        fclose(file);
        return -1;
    }

    long fileSize = ftell(file);

    if (fileSize < 0) {
        fclose(file);
        return -1;
    }

    if (fseek(file, 0, SEEK_SET) != 0) {
        fclose(file);
        return -1;
    }

    /* Aloca memória para o arquivo */
    unsigned char* data = malloc((size_t)fileSize);

    if (data == NULL) {
        fclose(file);
        return -1;
    }

    /* Lê o arquivo inteiro */
    if (fread(data, 1, (size_t)fileSize, file) != (size_t)fileSize) {

        free(data);
        fclose(file);
        return -1;
    }

    fclose(file);

    /* Adiciona o conteúdo ao ZIP */
    int result = zipAddMemory(zip, name, data, (size_t)fileSize);

    free(data);

    return result;
}

#include <linux/limits.h>
#define STB_IMAGE_WRITE_IMPLEMENTATION
#include "cJSON.h"
#include "stb_image_write.h"
#include "zip.h"
#include <errno.h>
#include <limits.h>
#include <lpfhelper.h>
#include <lplattice.h>
#include <lputil.h>
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>

#define LINE_SIZE (1 << 20)

typedef struct {
    int L;
    char* palette;
    int frameRate;
    bool catalog;
    bool remove;
    bool debug;
} Parameters;

typedef struct {
    int value;
    int r, g, b;
} PaletteColor;

Parameters parseArguments(int argc, char* argv[]) {

    Parameters p = {.L = -1,
                    .palette = "default",
                    .frameRate = 0,
                    .catalog = false,
                    .remove = true,
                    .debug = false};

    for (int i = 1; i < argc - 1; i++) {

        if (strcmp(argv[i], "-L") == 0 && i + 1 < argc) {
            p.L = atoi(argv[++i]);
        } else if (strcmp(argv[i], "-P") == 0 && i + 1 < argc) {
            p.palette = argv[++i];
        } else if (strcmp(argv[i], "-G") == 0 && i + 1 < argc) {
            p.frameRate = atoi(argv[++i]);
        } else if (strcmp(argv[i], "-C") == 0 && i + 1 < argc) {
            p.catalog = true;
        } else if (strcmp(argv[i], "-m") == 0 && i + 1 < argc) {
            p.remove = false;
        } else if (strcmp(argv[i], "-D") == 0 && i + 1 < argc) {
            p.debug = true;
        } else {
            fprintf(stderr, "Unknown parameter: %s\n", argv[i]);
            exit(EXIT_FAILURE);
        }
    }

    return p;
}

PaletteColor createColor(int value, int colorDec) {
    return (PaletteColor){.value = value,
                          .r = (colorDec >> 16) & 0xFF,
                          .g = (colorDec >> 8) & 0xFF,
                          .b = colorDec & 0xFF};
}

void printParameters(const Parameters params) {

    printf("L: %d\n", params.L);
    printf("Palette: %s\n", params.palette);
    printf("Export Gif: %s (%d)\n", params.frameRate > 0 ? "true" : "false", params.frameRate);
    printf("Maintain files: %s\n", params.remove ? "false" : "true");
}

void cleanPixelMatrix();
void createOverallScript();
void addImageToPanel(int index, char* filename);
int countLines(FILE*);
int readLine();
void createGif(const char*);
void fitLengthSize();
cJSON* readConfigFile();
int readPalette(cJSON*);
int createDefaultConfigFile();

char path[PATH_MAX];
int N;
FILE *matrixFile, *scripFile;
unsigned char* pixels;
Parameters p;

PaletteColor palette[100];
int paletteSize = 0;
int main(int argc, char** argv) {

    snprintf(path, sizeof(path), "%s/.config/matrix", getenv("HOME"));

    p = parseArguments(argc, argv);
    if (argc <= 1) {
        fprintf(stderr, "Select a file using 'matrix <params> <file>'\n");
        exit(EXIT_FAILURE);
    }
    matrixFile = fopen(argv[argc - 1], "r");
    if (matrixFile == NULL) {
        fprintf(stderr, "File '%s' not found\n", argv[argc - 1]);
        exit(EXIT_FAILURE);
    } else {
        N = countLines(matrixFile);
        fprintf(stderr, "Found file with %d lines of data\n", N);

        fitLengthSize();

        // restart read point
        fclose(matrixFile);
        matrixFile = fopen(argv[argc - 1], "r");
    }

    cJSON* json = readConfigFile();
    if (json == NULL) {
        printf("nu\n");
        if (createDefaultConfigFile()) {
            printf("A\n");
        } else {
            printf("b\n");
        }
    }
    readPalette(json);

    if (p.catalog) {
        scripFile = fopen("matrix/manual.tex", "w");
        if (scripFile == NULL) {
            fprintf(stderr, "File '%s' not found\n", argv[argc - 1]);
            exit(EXIT_FAILURE);
        }
        createOverallScript();
    }

    Zip* zip = zipOpen("matrix/matrix.zip");

    if (zip == NULL) {
        fprintf(stderr, "Could not create ZIP\n");
        exit(EXIT_FAILURE);
    }

    if (p.debug)
        printParameters(p);
    pixels = safeMAlloc(p.L * p.L * 3 * sizeof(unsigned char));
    int f = 1, matrixCount = 0;
    while (f) {

        char filename[256];
        char name[128];
        char zipName[64];

        snprintf(name, sizeof(name), "matrix_%04d.png", matrixCount);
        snprintf(filename, sizeof(filename), "matrix/%s", name);
        snprintf(zipName, sizeof(zipName), "matrix_%04d.png", matrixCount);

        cleanPixelMatrix();
        f = readLine();
        if (f) {
            if (!stbi_write_png(filename, p.L, p.L, 3, pixels, p.L * 3)) {
                fprintf(stderr, "Could not write %s\n", filename);
                exit(EXIT_FAILURE);
            }
            if (p.catalog)
                addImageToPanel(matrixCount, name);
            if (zipAddFile(zip, zipName, filename) != 0) {
                fprintf(stderr, "Could not add %s to ZIP\n", filename);
                exit(EXIT_FAILURE);
            }
        }
        matrixCount++;
    }

    if (zipClose(zip) != 0) {
        fprintf(stderr, "Could not finalize ZIP\n");
        exit(EXIT_FAILURE);
    }
    free(pixels);
    if (p.frameRate > 0) {
        createGif("matrix");
    }
    if (p.catalog) {

        char command[1024];

        snprintf(command, sizeof(command), "cd matrix/ && pdflatex manual.tex t.pdf");
        fprintf(scripFile, "\\end{tikzpicture}\n");
        fprintf(scripFile, "\\end{document}\n");
        fclose(scripFile);
        int result = system(command);
        if (result != 0) {
            fprintf(stderr, "Could not finalize catalog. (Maybe a problem with pdflatex?)\n");
        }
        if (!p.debug) {
            remove("matrix/manual.aux");
            remove("matrix/manual.log");
            remove("matrix/manual.tex");
        }
    }

    if (p.remove) {
        for (int i = 0; i < matrixCount; i++) {
            char filename[1024];
            snprintf(filename, sizeof(filename), "matrix/matrix_%04d.png", i);
            remove(filename);
        }
    }

    fclose(matrixFile);
    return 0;
}
void cleanPixelMatrix() {
    for (int i = 0; i < p.L * p.L * 3; i++) {
        pixels[i] = 0;
    }
}

void fitLengthSize() {

    char line[LINE_SIZE];
    if (fgets(line, LINE_SIZE, matrixFile) != NULL) {

        char* elements = strtok(line, " \n");
        int size = 0;
        while (elements != NULL) {
            size++;
            elements = strtok(NULL, " \n");
        }

        if (size % p.L != 0) {
            for (int guess = (int)floor(sqrt(size)); guess < size; guess++) {
                if (size % guess == 0) {
                    fprintf(stderr, "Pointed length of %d do not fit for given matrix\n", p.L);
                    p.L = guess;
                    fprintf(stderr, "Using %d instead!\n", p.L);
                    return;
                }
            }
            fprintf(stderr, "Unable to find factors for the size %d!\n", size);
            exit(EXIT_FAILURE);
        }
    }
}

void getColor(int* r, int* g, int* b, int value) {
    for (int i = 0; i < paletteSize; i++) {
        if (palette[i].value == value) {
            *r = palette[i].r;
            *g = palette[i].g;
            *b = palette[i].b;
            return;
        }
    }
    if (strcmp("default", p.palette)) {
        // fprintf(
        //     stderr,
        //    "Unable to find color for the value %d on the given matrix, using default values!\n",
        //   value);
    }

    setupRandom((unsigned int)(value * 1234567890));
    *r = randomInt(256);
    *g = randomInt(256);
    *b = randomInt(256);
}

void printPixel(int index, int value) {
    int i = index * 3;

    int r, g, b;
    getColor(&r, &g, &b, value);

    pixels[i + 0] = r;
    pixels[i + 1] = g;
    pixels[i + 2] = b;
}

void createOverallScript() {

    fprintf(scripFile, "\\documentclass[tikz,border=3pt]{standalone}");
    fprintf(scripFile, "\\usepackage{graphicx}\n");
    fprintf(scripFile, "\\usepackage{tikz}\n");
    fprintf(scripFile, "\\usetikzlibrary{matrix}\n");
    fprintf(scripFile, "\\pagestyle{empty}\n");
    fprintf(scripFile, "\\begin{document}\n");
    fprintf(scripFile, "\\begin{tikzpicture}\n");
}
void addImageToPanel(int index, char* filename) {
    int width = (int)ceil(sqrt(N));
    float w = 5;
    int xi = (index % width), yi = (int)(index / width);
    float x = xi * (w * 1.05), y = -yi * (w * 1.05);
    fprintf(scripFile,
            "\\node[inner sep=0pt, draw, line width = %.2fcm] at (%.2fcm, "
            "%.2fcm){\\includegraphics[width = %.2fcm]{%s}};\n",
            w * 0.025, x, y, w, filename);
    fprintf(scripFile,
            "  \\node[anchor=north west, fill = white, draw, line width = %.2fcm,  "
            "font=\\fontsize{%.2fcm}{%.2fcm}\\selectfont] at (%.2fcm, %.2fcm) "
            "{%d};\n",
            w * 0.01, w * 0.25, w * 0.25, x - 0.5 * w, y + .5 * w, index);
}

int readLine() {
    char* line = safeMAlloc((size_t)LINE_SIZE);
    int count = 0;
    if (fgets(line, LINE_SIZE, matrixFile) != NULL) {
        char* elements = strtok(line, " \n");
        int elementInt = -1;
        while (elements != NULL) {
            elementInt = atoi(elements);
            printPixel(count, elementInt);
            count++;
            elements = strtok(NULL, " \n");
        }
        free(line);
        return 1;
    }
    free(line);
    return 0;
}

int countLines(FILE* file) {
    int count = 0;
    char line[LINE_SIZE];

    while (fgets(line, sizeof(line), file) != NULL)
        count++;

    rewind(file);

    return count;
}

void createGif(const char* directory) {

    char command[1024];

    snprintf(command, sizeof(command),
             "cd \"%s\" && "
             "ffmpeg -y -framerate %d "
             "-i 'matrix_%%04d.png' "
             "-vf \"palettegen=max_colors=256:reserve_transparent=0\" "
             "palette.png && "
             "ffmpeg -y -framerate %d "
             "-i 'matrix_%%04d.png' "
             "-i palette.png "
             "-lavfi \"[0:v][1:v]paletteuse=dither=none\" "
             "animation.gif "
             "> /dev/null 2>&1",
             directory, p.frameRate, p.frameRate);

    int status = system(command);

    if (status != 0) {
        fprintf(stderr, "Error creating GIF\n");
    }
}

cJSON* readConfigFile() {

    char filename[PATH_MAX];
    if (strlen(path) + strlen("/palettes.json") + 1 > sizeof(filename)) {
        fprintf(stderr, "Path too long\n");
        return EXIT_FAILURE;
    }

    snprintf(filename, sizeof(filename), "%s/palettes.json", path);
    FILE* file = fopen(filename, "rb");

    if (file == NULL) {
        return NULL;
    }

    fseek(file, 0, SEEK_END);
    long size = ftell(file);
    rewind(file);

    char* text = malloc((size_t)size + 1);

    if (text == NULL) {
        fclose(file);
        return NULL;
    }

    size_t read = fread(text, 1, (size_t)size, file);
    text[read] = '\0';

    fclose(file);
    cJSON* json = cJSON_Parse(text);
    free(text);

    return json;
}

int readPalette(cJSON* json) {
    cJSON* defaultPalette = cJSON_GetObjectItem(json, p.palette);

    if (!cJSON_IsObject(defaultPalette)) {
        fprintf(stderr, "Invalid palette, using default palette!\n");
        defaultPalette = cJSON_GetObjectItem(json, "default");
    }

    if (!cJSON_IsObject(defaultPalette)) {
        fprintf(stderr, "Default palette corrupted!\n");
        cJSON_Delete(json);
        return EXIT_FAILURE;
    }

    cJSON* item;

    cJSON_ArrayForEach(item, defaultPalette) {
        int key = atoi(item->string);
        int color = (int)strtol(item->valuestring + 1, NULL, 16);
        palette[paletteSize] = createColor(key, color);
        paletteSize++;
    }
    return 0;
}

int createDefaultConfigFile(void) {
    if (mkdir(path, 0755) != 0 && errno != EEXIST) {
        fprintf(stderr, "Could not create directory '%s'\n", path);
        return EXIT_FAILURE;
    }

    char filename[PATH_MAX];

    if (strlen(path) + strlen("/palettes.json") + 1 > sizeof(filename)) {
        fprintf(stderr, "Path too long\n");
        return EXIT_FAILURE;
    }

    snprintf(filename, sizeof(filename), "%s/palettes.json", path);

    cJSON* json = cJSON_CreateObject();
    cJSON* defaultPalette = cJSON_CreateObject();

    if (json == NULL || defaultPalette == NULL) {
        fprintf(stderr, "Could not create JSON objects\n");
        cJSON_Delete(json);
        cJSON_Delete(defaultPalette);
        return EXIT_FAILURE;
    }

    cJSON_AddStringToObject(defaultPalette, "+1", "#ff0000");
    cJSON_AddStringToObject(defaultPalette, "-1", "#0000ff");

    cJSON_AddItemToObject(json, "default", defaultPalette);

    char* text = cJSON_Print(json);
    if (text == NULL) {
        fprintf(stderr, "Could not serialize JSON\n");
        cJSON_Delete(json);
        return EXIT_FAILURE;
    }

    FILE* file = fopen(filename, "w");
    if (file == NULL) {
        fprintf(stderr, "Could not create '%s'\n", filename);
        free(text);
        cJSON_Delete(json);
        return EXIT_FAILURE;
    }

    fprintf(file, "%s\n", text);

    fclose(file);
    free(text);
    cJSON_Delete(json);

    return EXIT_SUCCESS;
}

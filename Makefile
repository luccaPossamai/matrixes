INCLUDES = headers
LIB = lib
TARGET = program.c zip.c cJSON.c

comp: $(TARGET)
	gcc -I$(INCLUDES) -L$(LIB) -O3 -o run $(TARGET) -Wall -llplibs -lm
comprun: $(TARGET)
	gcc -I$(INCLUDES) -L$(LIB) -O3 -o run $(TARGET) -Wall -llplibs -lm
	./run
debug: $(TARGET)
	gcc -DSEED=123456789 -DEXPORT_MATRIX=1 -g -I$(INCLUDES) -L$(LIB) -O0 -fsanitize=address -o run $(TARGET).c -Wall -llplibs -lm
	./run
plot: $(TARGET)
	gcc -DFORCE_SEED=123456789 -DPLOT=1 -I$(INCLUDES) -L$(LIB) -O3 -o run $(TARGET) -Wall -llplibs -lm
	./run | gnuplot
clean:
	rm -f run

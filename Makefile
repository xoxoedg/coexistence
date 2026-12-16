CC = gcc
CFLAGS = -Wall -Wextra -Wconversion -std=gnu11 -O2 -g
DEPFLAGS = -MMD -MP
BUILD = build
SRC = $(wildcard src/*.c src/*/*.c)
OBJ = $(SRC:src/%.c=$(BUILD)/%.o)
DEP = $(OBJ:.o=.d) $(BUILD)/benchmark/bench.d $(BUILD)/benchmark/bench_iouring.d $(BUILD)/benchmark/common.d
.PHONY: clean


LIB_OBJ = $(filter-out $(BUILD)/main.o, $(OBJ))

$(BUILD)/main: $(OBJ)
	$(CC) $(CFLAGS) $^ -o $@ 

$(BUILD)/bench: $(BUILD)/benchmark/bench.o $(LIB_OBJ) $(BUILD)/benchmark/common.o
	$(CC) $(CFLAGS) $^ -o $@ -lm

$(BUILD)/bench_iouring: $(BUILD)/benchmark/bench_iouring.o $(BUILD)/benchmark/common.o
	$(CC) $(CFLAGS) $^ -o $@ -lm -luring


$(BUILD)/benchmark/%.o: benchmark/%.c
	@mkdir -p $(dir $@)
	$(CC) $(CFLAGS) $(DEPFLAGS) -c $< -o $@


$(BUILD)/%.o: src/%.c
	@mkdir -p $(dir $@)
	$(CC) $(CFLAGS) $(DEPFLAGS) -c $<  -o $@


clean:
	rm -rf $(BUILD) 


-include $(DEP)

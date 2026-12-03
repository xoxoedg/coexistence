CC = gcc
CFLAGS = -Wall -Wextra -Wconversion -std=gnu11 -02 -g
DEPFLAGS = -MMD -MP
BUILD = build
SRC = $(wildcard src/*.c src/*/*.c)
OBJ = $(SRC:src/%.c=$(BUILD)/%.o)
DEP = $(OBJ:.o=.d) $(BUILD)/benchmark/bench.d
.PHONY: clean


LIB_OBJ = $(filter-out $(BUILD)/main.o, $(OBJ))

$(BUILD)/main: $(OBJ)
	$(CC) $(CFLAGS) $^ -o $@ 

$(BUILD)/bench: $(BUILD)/benchmark/bench.o $(LIB_OBJ)
	$(CC) $(CFLAGS) $^ -o $@

$(BUILD)/benchmark/%.o: benchmark/%.c
	@mkdir -p $(dir $@)
	$(CC) $(CFLAGS) $(DEPFLAGS) -c $< -o $@


$(BUILD)/%.o: src/%.c
	@mkdir -p $(dir $@)
	$(CC) $(CFLAGS) $(DEPFLAGS) -c $<  -o $@


clean:
	rm -rf $(BUILD) 


-include $(DEP)

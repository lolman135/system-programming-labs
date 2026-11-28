FW := ../firmware
BUILD := build
CC := gcc
V ?= 0
Q := $(if $(filter 1,$(V)),,@)

UNDER_TEST := \
  $(FW)/Interfaces/Src/hw_status.c \
  $(FW)/Devices/Src/fixmath.c \
  $(FW)/Devices/Src/font5x7.c \
  $(FW)/Devices/Src/ldr.c \
  $(FW)/Devices/Src/sdcard.c \
  $(FW)/Devices/Src/servo.c \
  $(FW)/Devices/Src/ssd1306.c \
  $(FW)/App/Src/fmt.c \
  $(FW)/App/Src/journal.c \
  $(FW)/App/Src/perf.c \
  $(FW)/App/Src/track.c

TEST_SRC := $(wildcard host/*.c)

INC := -I$(FW)/Interfaces/Inc -I$(FW)/Devices/Inc -I$(FW)/App/Inc -Ihost
SAN := -fsanitize=address,undefined -fno-sanitize-recover=all -fno-omit-frame-pointer
CFLAGS := -std=gnu11 -O0 -g -Wall -Wextra -Werror -Wconversion -Wno-sign-conversion $(INC) $(SAN)
COV := --coverage

obj = $(addprefix $(BUILD)/,$(notdir $(1:.c=.o)))
UT_OBJ := $(call obj,$(UNDER_TEST))
TEST_OBJ := $(call obj,$(TEST_SRC))

vpath %.c $(sort $(dir $(UNDER_TEST))) host

.PHONY: all run coverage clean
all: coverage

$(UT_OBJ): $(BUILD)/%.o: %.c host.mk
	@mkdir -p $(BUILD)
	@echo "CC  $<"
	$(Q)$(CC) -c $(CFLAGS) $(COV) $(abspath $<) -o $@

$(TEST_OBJ): $(BUILD)/%.o: %.c host.mk
	@mkdir -p $(BUILD)
	@echo "CC  $<"
	$(Q)$(CC) -c $(CFLAGS) $< -o $@

$(BUILD)/host_tests: $(UT_OBJ) $(TEST_OBJ)
	@echo "LD  $@"
	$(Q)$(CC) $(SAN) $(COV) $^ -lm -o $@

run: $(BUILD)/host_tests
	@rm -f $(BUILD)/*.gcda
	ASAN_OPTIONS=detect_leaks=0 ./$(BUILD)/host_tests

coverage: run
	@mkdir -p $(BUILD)/coverage
	gcovr --root .. --object-directory $(BUILD) --filter '.*/firmware/' \
	  --print-summary --txt $(BUILD)/coverage.txt --html-details $(BUILD)/coverage/index.html
	@cat $(BUILD)/coverage.txt

clean:
	rm -rf $(BUILD)

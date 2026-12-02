# src/record: the video recorder, a mode of wo4k-video.exe (--record), which
# src/video/module.mk links; src/record/record_program.c documents its command
# line. It is not a program of its own file because updaters already in use
# refuse a package with an executable they do not know.

RECORD_CORE_OBJECTS := $(BUILD)/obj/src/record/record_core.o
RECORD_OBJECTS := $(RECORD_CORE_OBJECTS) \
	$(patsubst %,$(BUILD)/obj/src/record/%.o,record_capture record_file \
		record_log record_program record_sound)
# Direct3D, DXGI, Media Foundation and the audio devices are loaded at run
# time from System32, so only GUID libraries and always-present system DLLs
# are linked.
RECORD_LIBS := -lmfuuid -ldxguid -lwinmm

# --- Tests (sources in tests/record) ----------------------------------------
# test_record_core: unit tests of the pure helpers.
# test_record_probe: the built recorder makes a file, and what is in it.
RECORD_TEST_CORE := $(BUILD)/tests/test_record_core.exe
RECORD_TEST_PROBE := $(BUILD)/tests/test_record_probe.exe
RECORD_TEST_OBJECTS := $(BUILD)/obj/tests/record/test_record_core.o \
	$(BUILD)/obj/tests/record/test_record_probe.o

$(RECORD_TEST_CORE): $(BUILD)/obj/tests/record/test_record_core.o $(RECORD_CORE_OBJECTS)
	$(call MKDIR,$(@D))
	$(CC) $(CONSOLE_LDFLAGS) $^ -o $@

$(RECORD_TEST_PROBE): $(BUILD)/obj/tests/record/test_record_probe.o
	$(call MKDIR,$(@D))
	$(CC) $(CONSOLE_LDFLAGS) $^ -o $@

$(RECORD_TEST_PROBE).run: runtime/wo4k-video.exe

TEST_PROGRAMS += $(RECORD_TEST_CORE) $(RECORD_TEST_PROBE)

DEPFILES += $(RECORD_OBJECTS:.o=.d) $(RECORD_TEST_OBJECTS:.o=.d)

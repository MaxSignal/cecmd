# Makefile for cecmd, the ReactOS command prompt for Windows CE.
#
#   make                      build cmd.exe for arm-mingw32ce
#   make TARGET=i386-mingw32ce
#
# Needs a CeGCC toolchain (https://github.com/MaxSignal/cegcc-build) in PATH.

TARGET ?= arm-mingw32ce
CC = $(TARGET)-gcc
WINDRES = $(TARGET)-windres
STRIP = $(TARGET)-strip

srcdir := $(dir $(lastword $(MAKEFILE_LIST)))
S = $(srcdir)src
OBJDIR ?= obj-$(TARGET)

CFLAGS ?= -O2 -Wall -Wno-unused-variable -Wno-unused-but-set-variable \
	-Wno-unused-function -Wno-missing-braces -Wno-pointer-sign
# mingw32ce gcc predefines UNICODE and _UNICODE.
RCDEFS = -DUNICODE -D_UNICODE
INCLUDES = -I$(S)/wince/include -I$(S)/cmd -I$(S)/conutils
CPPFLAGS_ALL = $(INCLUDES) -include $(S)/wince/include/cecompat.h
LANGUAGES = -DLANGUAGE_EN_US -DLANGUAGE_JA_JP

# wcwidth.c is included by console.c.
CMD_SRC = $(filter-out $(S)/cmd/wcwidth.c,$(wildcard $(S)/cmd/*.c))
CONUTILS_SRC = $(wildcard $(S)/conutils/*.c)
WINCE_SRC = $(wildcard $(S)/wince/*.c)

OBJS = $(patsubst $(S)/cmd/%.c,$(OBJDIR)/cmd/%.o,$(CMD_SRC)) \
       $(patsubst $(S)/conutils/%.c,$(OBJDIR)/conutils/%.o,$(CONUTILS_SRC)) \
       $(patsubst $(S)/wince/%.c,$(OBJDIR)/wince/%.o,$(WINCE_SRC)) \
       $(OBJDIR)/cmd.res.o

all: $(OBJDIR)/cmd.exe

$(OBJDIR)/cmd.exe: $(OBJS)
	$(CC) $(LDFLAGS) -o $@ $(OBJS) -lcommctrl
	$(STRIP) $@

$(OBJDIR)/cmd/%.o: $(S)/cmd/%.c $(S)/wince/include/cecompat.h
	@mkdir -p $(dir $@)
	$(CC) $(CPPFLAGS_ALL) $(CFLAGS) -c -o $@ $<

$(OBJDIR)/conutils/%.o: $(S)/conutils/%.c $(S)/wince/include/cecompat.h
	@mkdir -p $(dir $@)
	$(CC) $(CPPFLAGS_ALL) $(CFLAGS) -c -o $@ $<

# The console implementation calls the real functions.
$(OBJDIR)/wince/%.o: $(S)/wince/%.c $(S)/wince/cecon.h $(S)/wince/include/cecompat.h
	@mkdir -p $(dir $@)
	$(CC) -DCECON_NO_REMAP $(CPPFLAGS_ALL) $(CFLAGS) -c -o $@ $<

$(OBJDIR)/cmd.res.o: $(S)/cmd/cmd.rc $(wildcard $(S)/cmd/lang/*.rc)
	@mkdir -p $(dir $@)
	$(WINDRES) $(RCDEFS) $(LANGUAGES) -I$(S)/cmd -I$(S)/wince/include -i $< -o $@

clean:
	rm -rf $(OBJDIR)

.PHONY: all clean

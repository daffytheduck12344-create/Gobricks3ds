#---------------------------------------------------------------------------------
.SUFFIXES:
#---------------------------------------------------------------------------------

ifeq ($(strip $(DEVKITARM)),)
$(error "Please set DEVKITARM in your environment. export DEVKITARM=<path to>/devkitARM")
endif

TOPDIR ?= $(CURDIR)
include $(DEVKITARM)/3ds_rules

TARGET		:=	Roblox3DS_2015
BUILD		:=	build
SOURCES		:=	.
INCLUDES	:=	.

APP_TITLE	:=	Roblox 3DS (2015)
APP_DESCRIPTION	:=	Classic 2015 Roblox-style 3D Obby & Sandbox for Nintendo 3DS
APP_AUTHOR	:=	3DS Homebrew

ARCH	:=	-march=armv6k -mtune=mpcore -mfloat-abi=hard -mtp=soft

CFLAGS	:=	-g -Wall -O2 -mword-relocations \
			-fomit-frame-pointer -ffunction-sections \
			$(ARCH)

CFLAGS	+=	$(INCLUDE) -D__3DS__

CXXFLAGS	:= $(CFLAGS) -fno-rtti -fno-exceptions -std=gnu++17

ASFLAGS	:=	-g $(ARCH)
LDFLAGS	=	-specs=3dsx.specs -g $(ARCH) -Wl,-Map,$(notdir $*.map)

LIBS	:= -lcitro2d -lcitro3d -lctru -lm
LIBDIRS	:= $(CTRULIB)

ifneq ($(BUILD),$(notdir $(CURDIR)))

export OUTPUT	:=	$(CURDIR)/$(TARGET)
export TOPDIR	:=	$(CURDIR)

export VPATH	:=	$(CURDIR)
export DEPSDIR	:=	$(CURDIR)/$(BUILD)

CFILES		:=	$(notdir $(wildcard *.c))
CPPFILES	:=	$(notdir $(wildcard *.cpp))
SFILES		:=	$(notdir $(wildcard *.s))
PICAFILES	:=	$(notdir $(wildcard *.v.pica))

ifeq ($(strip $(CPPFILES)),)
	export LD	:=	$(CC)
else
	export LD	:=	$(CXX)
endif

export OFILES_SOURCES := $(CPPFILES:.cpp=.o) $(CFILES:.c=.o) $(SFILES:.s=.o)
export OFILES_BIN := $(PICAFILES:.v.pica=.shbin.o)
export OFILES := $(OFILES_BIN) $(OFILES_SOURCES)

export HFILES := $(PICAFILES:.v.pica=_shbin.h)

export INCLUDE	:=	-I$(CURDIR) \
			$(foreach dir,$(LIBDIRS),-I$(dir)/include) \
			-I$(CURDIR)/$(BUILD)

export LIBPATHS	:=	$(foreach dir,$(LIBDIRS),-L$(dir)/lib)

.PHONY: $(BUILD) clean all cia

all: cia

$(BUILD):
	@[ -d $@ ] || mkdir -p $@
	@$(MAKE) --no-print-directory -C $(BUILD) -f $(CURDIR)/Makefile

cia: $(BUILD)
	@smdhtool --create "$(APP_TITLE)" "$(APP_DESCRIPTION)" "$(APP_AUTHOR)" $(DEVKITPRO)/libctru/default_icon.png $(TARGET).smdh
	@makerom -f cia -o $(TARGET).cia -elf $(TARGET).elf -rsf app.rsf -icon $(TARGET).smdh -target t -exefslogo

clean:
	@echo clean ...
	@rm -fr $(BUILD) $(TARGET).elf $(TARGET).smdh $(TARGET).cia

else

DEPENDS	:=	$(OFILES:.o=.d)

$(OUTPUT).elf	:	$(OFILES)

%.shbin.o %_shbin.h : %.v.pica
	@echo $(notdir $<)
	$(eval SHBIN := $(CURDIR)/$*.shbin)
	@picasso -o $(SHBIN) $<
	@bin2s $(SHBIN) | $(AS) -o $*.shbin.o
	@echo "extern const u8" `(echo $(notdir $(SHBIN)) | sed -e 's/^\([0-9]\)/_\1/' | tr . _)`"_end[];" > $*_shbin.h
	@echo "extern const u8" `(echo $(notdir $(SHBIN)) | sed -e 's/^\([0-9]\)/_\1/' | tr . _)`"[];" >> $*_shbin.h
	@echo "extern const u32" `(echo $(notdir $(SHBIN)) | sed -e 's/^\([0-9]\)/_\1/' | tr . _)`"_size;" >> $*_shbin.h

-include $(DEPENDS)

endif

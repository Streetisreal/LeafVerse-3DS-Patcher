#---------------------------------------------------------------------------------
# LeafVerse 3DS Patcher - build with devkitARM (devkitPro)
#---------------------------------------------------------------------------------
.SUFFIXES:

ifeq ($(strip $(DEVKITARM)),)
$(error "Please set DEVKITARM in your environment. export DEVKITARM=<path to>devkitARM")
endif

TOPDIR ?= $(CURDIR)
include $(DEVKITARM)/3ds_rules

TARGET          :=  LeafVerse3DSPatcher
BUILD           :=  build
SOURCES         :=  source
DATA            :=
GRAPHICS        :=  gfx
GFXBUILD        :=  $(ROMFS)/gfx
INCLUDES        :=  include
ROMFS           :=  romfs

APP_TITLE       :=  LeafVerse Patcher
APP_DESCRIPTION :=  Install or remove LeafVerse
APP_AUTHOR      :=  Streetisreal
ICON            :=  meta/icon.png

ARCH     :=  -march=armv6k -mtune=mpcore -mfloat-abi=hard -mtp=soft
CFLAGS   :=  -g -Wall -O2 -mword-relocations -ffunction-sections $(ARCH) $(INCLUDE) -D__3DS__
CXXFLAGS :=  $(CFLAGS) -fno-rtti -fno-exceptions -std=gnu++11
ASFLAGS  :=  -g $(ARCH)
LDFLAGS   =  -specs=3dsx.specs -g $(ARCH) -Wl,-Map,$(notdir $*.map)

LIBS     :=  -lcurl -lmbedtls -lmbedx509 -lmbedcrypto -lz -lcitro2d -lcitro3d -lctru -lm
LIBDIRS  :=  $(PORTLIBS) $(CTRULIB)

ifneq ($(BUILD),$(notdir $(CURDIR)))

export OUTPUT   :=  $(CURDIR)/$(TARGET)
export TOPDIR   :=  $(CURDIR)
export VPATH    :=  $(foreach dir,$(SOURCES),$(CURDIR)/$(dir)) $(foreach dir,$(DATA),$(CURDIR)/$(dir))
export DEPSDIR  :=  $(CURDIR)/$(BUILD)

CFILES   :=  $(foreach dir,$(SOURCES),$(notdir $(wildcard $(dir)/*.c)))
GFXFILES :=  $(foreach dir,$(GRAPHICS),$(notdir $(wildcard $(dir)/*.t3s)))
export ROMFS_T3XFILES := $(patsubst %.t3s, $(GFXBUILD)/%.t3x, $(GFXFILES))
export LD       :=  $(CC)
export OFILES   :=  $(CFILES:.c=.o)
export INCLUDE  :=  $(foreach dir,$(INCLUDES),-I$(CURDIR)/$(dir)) $(foreach dir,$(LIBDIRS),-I$(dir)/include) -I$(CURDIR)/$(BUILD)
export LIBPATHS :=  $(foreach dir,$(LIBDIRS),-L$(dir)/lib)

export APP_ICON := $(TOPDIR)/$(ICON)
export _3DSXFLAGS += --smdh=$(CURDIR)/$(TARGET).smdh
export _3DSXFLAGS += --romfs=$(CURDIR)/$(ROMFS)

.PHONY: $(BUILD) clean all

all: $(BUILD)

$(BUILD): $(ROMFS_T3XFILES)
	@[ -d $@ ] || mkdir -p $@
	@$(MAKE) --no-print-directory -C $(BUILD) -f $(CURDIR)/Makefile

$(GFXBUILD)/%.t3x: $(GRAPHICS)/%.t3s
	@mkdir -p $(GFXBUILD)
	@echo $(notdir $<)
	@tex3ds -i $< -o $@

clean:
	@echo clean ...
	@rm -fr $(BUILD) $(GFXBUILD) $(TARGET).3dsx $(TARGET).smdh $(TARGET).elf $(TARGET).cia

else

DEPENDS := $(OFILES:.o=.d)

$(OUTPUT).3dsx : $(OUTPUT).elf $(OUTPUT).smdh
$(OUTPUT).elf  : $(OFILES)

-include $(DEPENDS)

endif

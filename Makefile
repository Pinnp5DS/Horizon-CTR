#------------------------------------------------------------------------------
# Makefile devkitPro - Compilation C + Conversion PNG -> T3X + 3DSX uniquement
#------------------------------------------------------------------------------

TARGET      := HorizonCTR
BUILD       := build
SOURCE      := src
ROMFS       := romfs
GFX         := gfx
ASSETS      := assets

DEVKITPRO   ?= /opt/devkitpro
DEVKITARM   ?= $(DEVKITPRO)/devkitARM

CC          := $(DEVKITARM)/bin/arm-none-eabi-gcc
_3DSXTOOL   := $(DEVKITPRO)/tools/bin/3dsxtool
TEX3DS      := $(DEVKITPRO)/tools/bin/tex3ds
SMDHTOOL    := $(DEVKITPRO)/tools/bin/smdhtool

APP_TITLE       := HorizonCTR
APP_DESCRIPTION := Nintendo Switch 2 Launcher for 3DS
APP_AUTHOR      := Pinnp5

ICON        := $(ASSETS)/icon.png
SMDH        := $(TARGET).smdh

INCLUDES := -I$(DEVKITPRO)/libctru/include
ARCH     := -march=armv6k -mtune=mpcore -mfloat-abi=hard -mfpu=vfp
CFLAGS   := -g -Wall -O2 $(ARCH) $(INCLUDES) -D__3DS__
LDFLAGS  := -specs=3dsx.specs $(ARCH) -L$(DEVKITPRO)/libctru/lib
LIBS     := -lcitro2d -lcitro3d -lctru -lm

#------------------------------------------------------------------------------
# Fichiers sources et textures
#------------------------------------------------------------------------------

SOURCES   := $(wildcard $(SOURCE)/*.c)
OBJECTS   := $(patsubst $(SOURCE)/%.c,$(BUILD)/%.o,$(SOURCES))
PNG_FILES := $(wildcard $(GFX)/*.png)
T3X_FILES := $(patsubst $(GFX)/%.png,$(ROMFS)/%.t3x,$(PNG_FILES))

#------------------------------------------------------------------------------
# Règles de build
#------------------------------------------------------------------------------

all: textures $(SMDH) $(TARGET).3dsx

# Conversion PNG -> T3X
textures: $(T3X_FILES)

$(ROMFS)/%.t3x: $(GFX)/%.png
	@mkdir -p $(ROMFS)
	@echo "Tex3DS -> $<"
	$(TEX3DS) $< -o $@

# Création SMDH (Icône + Infos de l'homebrew)
$(SMDH): $(ICON)
	@echo "Création du SMDH..."
	$(SMDHTOOL) --create \
		"$(APP_TITLE)" \
		"$(APP_DESCRIPTION)" \
		"$(APP_AUTHOR)" \
		$(ICON) \
		$@

# Compilation de l'ELF
$(TARGET).elf: $(OBJECTS)
	@echo "Link..."
	$(CC) $(LDFLAGS) $(OBJECTS) $(LIBS) -o $@

# Création du .3dsx final
$(TARGET).3dsx: $(TARGET).elf $(SMDH)
	@echo "Création du .3dsx..."
	$(_3DSXTOOL) $< $@ --romfs=$(ROMFS) --smdh=$(SMDH)

# Compilation des fichiers C
$(BUILD)/%.o: $(SOURCE)/%.c
	@mkdir -p $(BUILD)
	@echo "Compilation $<"
	$(CC) $(CFLAGS) -c $< -o $@

#------------------------------------------------------------------------------
# Nettoyage
#------------------------------------------------------------------------------

clean:
	@echo "Nettoyage..."
	rm -rf $(BUILD)
	rm -f $(TARGET).elf
	rm -f $(TARGET).3dsx
	rm -f $(TARGET).smdh
	rm -f $(ROMFS)/*.t3x

.PHONY: all clean textures
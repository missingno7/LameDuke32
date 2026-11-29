# Game/component definitions consumed by the common GNUmakefile rules.
# The historical world is the only world dependency of this target.
ifneq ($(PLATFORM),WINDOWS)
    $(error The LameDuke platform frontend is currently Windows-only)
endif
ifneq (,$(filter-out lameduke-audio lameduke-counter lameduke-host lameduke-video cleanlameduke,$(MAKECMDGOALS)))
    ifneq ($(BITS),32)
        $(error LameDuke world pointers are not x64-safe yet; select an i686 compiler)
    endif
endif
ifneq (,$(filter-out lameduke-counter lameduke-host cleanlameduke,$(MAKECMDGOALS)))
    ifneq ($(RENDERTYPE)$(SDL_TARGET),SDL2)
        $(error LameDuke uses the shared SDL2 frontend; no Win32 fallback is built)
    endif
endif

lameduke := lameduke
lameduke_root := $(source)/lameduke
lameduke_src := $(lameduke_root)
lameduke_obj := $(obj)/core
lameduke_world :=
lameduke_game := lameduke32
lameduke_game_output_dir := $(obj)/
lameduke_game_proper := LameDuke32
lameduke_game_deps := ldplatform ldbridge ldaudio host startup counter sdlhost
lameduke_game_ldflags := -Wl,--subsystem,console -Wl,--gc-sections -ldsound -lavrt
lameduke_game_objs := $(patsubst $(lameduke_src)/%,%,$(wildcard \
    $(lameduke_src)/*.c $(lameduke_src)/engine/*.c $(lameduke_src)/game/*.c))

PYTHON ?= python
lameduke_game_postlink = "$(PYTHON)" -B tools/lameduke/build_metadata.py --receipt

# Historical headers precede modern Build headers only for historical C units.
# No historical macros are force-included into shared C/C++ components.
lameduke_includes := -I$(lameduke_root)/include -I$(lameduke_root)/engine -I$(lameduke_root)/game
lameduke_cc = $(CC) $(lameduke_includes) $(CONLYFLAGS) $(COMMONFLAGS) $(CWARNS) $(CONLYWARNS) $(COMPILERFLAGS) $(CUSTOMOPT)
lameduke_cflags := -std=gnu99 -g -DLAMEDUKE_NATIVE=1 -fwrapv -fcommon \
    -Wno-unknown-pragmas -Wno-implicit-function-declaration -Wno-implicit-int \
    -Wno-int-conversion -Wno-incompatible-pointer-types \
    -Werror=pointer-to-int-cast -Werror=int-to-pointer-cast \
    -include $(lameduke_root)/include/ld_platform.h

ldplatform := ldplatform
ldplatform_src := $(lameduke_root)/platform
ldplatform_obj := $(obj)/platform
ldplatform_cc = $(lameduke_cc)
ldplatform_objs := $(patsubst $(ldplatform_src)/%,%,$(wildcard $(ldplatform_src)/*.c))
ldplatform_cflags := $(filter-out -include $(lameduke_root)/include/ld_platform.h,$(lameduke_cflags))

ldbridge := ldbridge
ldbridge_src := $(lameduke_root)/platform
ldbridge_obj := $(obj)/bridge
ldbridge_objs := $(patsubst $(ldbridge_src)/%,%,$(wildcard $(ldbridge_src)/*.cpp))
ldbridge_cflags := -std=gnu++17 -g -ffunction-sections -fdata-sections \
    -DAUDIOLIB_NO_SF2 -I$(lameduke_root)/include -I$(engine_src) -I$(audiolib_src)

# Compile the existing AudioLib source selection for this capability profile.
# Existing ports retain their normal codec/device options and object directory.
ldaudio := ldaudio
ldaudio_src := $(audiolib_src)
ldaudio_obj := $(obj)/ldaudio
ldaudio_objs := $(filter-out fx_cvars.cpp driver_sf2.cpp,$(audiolib_objs))
ldaudio_deps := $(audiolib_deps)
ldaudio_cflags := $(ldbridge_cflags)

.PHONY: lameduke32 lameduke-objects lameduke-audio lameduke-counter lameduke-host lameduke-video cleanlameduke lameduke-config lameduke-force
lameduke32: lameduke32$(EXESUFFIX)
lameduke32$(EXESUFFIX): $(obj)/lameduke32$(EXESUFFIX) lameduke-config
	"$(PYTHON)" -B tools/lameduke/build_metadata.py --publish
lameduke-objects: $(foreach i,$(call getdeps,lameduke,game),$(call expandobjs,$i))
lameduke-audio: $(foreach i,$(call unique,$(call expanddeps,ldbridge ldaudio host startup counter sdlhost)),$(call expandobjs,$i))
lameduke-counter: $(call expandobjs,counter)
lameduke-host: $(foreach i,$(call unique,$(call expanddeps,host startup counter sdlhost)),$(call expandobjs,$i))
lameduke-video: $(filter-out $(ldbridge_obj)/shared_audio.o,$(call expandobjs,ldbridge)) $(foreach i,$(call unique,$(call expanddeps,host startup counter sdlhost)),$(call expandobjs,$i))

# The configuration file changes only when the actual common build commands,
# compiler or component membership change. Its timestamp invalidates objects
# across flag/toolchain changes; dependency files handle individual headers.
export LD_BUILD_ROOT := $(obj)
export LD_BUILD_COMPONENTS := $(sort $(call getdeps,lameduke,game))
export LD_BUILD_CC := $(CC)
export LD_BUILD_CXX := $(CXX)
export LD_BUILD_OUTPUT := $(obj)/lameduke32$(EXESUFFIX)
export LD_BUILD_LINK = $(LINKER) -o $(LD_BUILD_OUTPUT) $(foreach i,$(call getdeps,lameduke,game),$(call expandobjs,$i)) $(GUI_LIBS) $(lameduke_game_ldflags) $(LIBDIRS) $(LIBS)
$(foreach i,$(LD_BUILD_COMPONENTS),$(eval export LD_COMPONENT_$(i)_SOURCES = $(call expandsrcs,$i)))
$(foreach i,$(LD_BUILD_COMPONENTS),$(eval export LD_COMPONENT_$(i)_OBJECTS = $(call expandobjs,$i)))
$(foreach i,$(LD_BUILD_COMPONENTS),$(eval export LD_COMPONENT_$(i)_COMPILE_C = $$(call component_cc,$(call parent,$i)) $$($(call parent,$i)_cflags)))
$(foreach i,$(LD_BUILD_COMPONENTS),$(eval export LD_COMPONENT_$(i)_COMPILE_CXX = $$(COMPILER_CXX) $$($(call parent,$i)_cflags)))

lameduke-config: $(obj)/configuration.json
$(obj)/configuration.json: lameduke-force | $(lameduke_obj)
	"$(PYTHON)" -B tools/lameduke/build_metadata.py --configure
$(foreach i,$(LD_BUILD_COMPONENTS),$(call expandobjs,$i)): $(obj)/configuration.json
cleanlameduke:
	"$(PYTHON)" -B tools/lameduke/build_metadata.py --clean

# Game/component definitions consumed by the common GNUmakefile rules.
# The historical world is the only world dependency of this target.
ifneq ($(PLATFORM),WINDOWS)
    $(error The LameDuke platform frontend is currently Windows-only)
endif
ifneq (,$(filter-out lameduke-reference-counter lameduke-reference-host cleanlameduke-reference,$(MAKECMDGOALS)))
    ifneq ($(RENDERTYPE)$(SDL_TARGET),SDL2)
        $(error LameDuke uses the shared SDL2 frontend; no Win32 fallback is built)
    endif
endif

ldreference_root := $(source)/lameduke/reference
ldreference_src := $(ldreference_root)
ldreference_obj := $(obj)/core
ldreference_world :=
ldreference_game := lameduke32-reference
ldreference_game_output_dir := $(obj)/
ldreference_game_proper := LameDuke32
ldreference_game_deps := ldplatform ldbridge ldaudio host startup counter sdlhost
ldreference_game_ldflags := -Wl,--subsystem,console -Wl,--gc-sections -ldsound -lavrt
ldreference_game_objs := $(patsubst $(ldreference_src)/%,%,$(wildcard \
    $(ldreference_src)/*.c $(ldreference_src)/engine/*.c $(ldreference_src)/game/*.c))

PYTHON ?= python
ldreference_game_postlink = "$(PYTHON)" -B tools/lameduke/build_metadata.py --receipt

# Historical headers precede modern Build headers only for historical C units.
# No historical macros are force-included into shared C/C++ components.
ldreference_includes := -I$(ldreference_root)/include -I$(ldreference_root)/engine -I$(ldreference_root)/game
ldreference_cc = $(CC) $(ldreference_includes) $(CONLYFLAGS) $(COMMONFLAGS) $(CWARNS) $(CONLYWARNS) $(COMPILERFLAGS) $(CUSTOMOPT)
ldreference_cflags := -std=gnu99 -g -DLAMEDUKE_NATIVE=1 -fwrapv -fcommon \
    -Wno-unknown-pragmas -Wno-implicit-function-declaration -Wno-implicit-int \
    -Werror=int-conversion -Werror=incompatible-pointer-types \
    -Werror=pointer-to-int-cast -Werror=int-to-pointer-cast \
    -include $(ldreference_root)/include/ld_platform.h

ldplatform := ldplatform
ldplatform_src := $(ldreference_root)/platform
ldplatform_obj := $(obj)/platform
ldplatform_cc = $(ldreference_cc)
ldplatform_objs := $(patsubst $(ldplatform_src)/%,%,$(wildcard $(ldplatform_src)/*.c))
ldplatform_cflags := $(filter-out -include $(ldreference_root)/include/ld_platform.h,$(ldreference_cflags))

ldbridge := ldbridge
ldbridge_src := $(ldreference_root)/platform
ldbridge_obj := $(obj)/bridge
ldbridge_objs := $(patsubst $(ldbridge_src)/%,%,$(wildcard $(ldbridge_src)/*.cpp))
ldbridge_cflags := -std=gnu++17 -g -ffunction-sections -fdata-sections \
    -DAUDIOLIB_NO_SF2 -I$(ldreference_root)/include -I$(engine_src) -I$(audiolib_src)

# Compile the existing AudioLib source selection for this capability profile.
# Existing ports retain their normal codec/device options and object directory.
ldaudio := ldaudio
ldaudio_src := $(audiolib_src)
ldaudio_obj := $(obj)/ldaudio
ldaudio_objs := $(filter-out fx_cvars.cpp driver_sf2.cpp,$(audiolib_objs))
ldaudio_deps := $(audiolib_deps)
ldaudio_cflags := $(ldbridge_cflags)

.PHONY: lameduke-reference lameduke-reference-objects lameduke-reference-audio lameduke-reference-counter lameduke-reference-host lameduke-reference-video cleanlameduke-reference lameduke-reference-config lameduke-reference-force
lameduke-reference: lameduke32-reference$(EXESUFFIX)
lameduke32-reference$(EXESUFFIX): $(obj)/lameduke32-reference$(EXESUFFIX) lameduke-reference-config
	"$(PYTHON)" -B tools/lameduke/build_metadata.py --publish
lameduke-reference-objects: $(foreach i,$(call getdeps,ldreference,game),$(call expandobjs,$i))
lameduke-reference-audio: $(foreach i,$(call unique,$(call expanddeps,ldbridge ldaudio host startup counter sdlhost)),$(call expandobjs,$i))
lameduke-reference-counter: $(call expandobjs,counter)
lameduke-reference-host: $(foreach i,$(call unique,$(call expanddeps,host startup counter sdlhost)),$(call expandobjs,$i))
lameduke-reference-video: $(filter-out $(ldbridge_obj)/shared_audio.o,$(call expandobjs,ldbridge)) $(foreach i,$(call unique,$(call expanddeps,host startup counter sdlhost)),$(call expandobjs,$i))

# The configuration file changes only when the actual common build commands,
# compiler or component membership change. Its timestamp invalidates objects
# across flag/toolchain changes; dependency files handle individual headers.
export LD_BUILD_ROOT := $(obj)
export LD_BUILD_COMPONENTS := $(sort $(call getdeps,ldreference,game))
export LD_BUILD_CC := $(CC)
export LD_BUILD_CXX := $(CXX)
export LD_BUILD_OUTPUT := $(obj)/lameduke32-reference$(EXESUFFIX)
export LD_BUILD_LINK = $(LINKER) -o $(LD_BUILD_OUTPUT) $(foreach i,$(call getdeps,ldreference,game),$(call expandobjs,$i)) $(GUI_LIBS) $(ldreference_game_ldflags) $(LIBDIRS) $(LIBS)
$(foreach i,$(LD_BUILD_COMPONENTS),$(eval export LD_COMPONENT_$(i)_SOURCES = $(call expandsrcs,$i)))
$(foreach i,$(LD_BUILD_COMPONENTS),$(eval export LD_COMPONENT_$(i)_OBJECTS = $(call expandobjs,$i)))
$(foreach i,$(LD_BUILD_COMPONENTS),$(eval export LD_COMPONENT_$(i)_COMPILE_C = $$(call component_cc,$(call parent,$i)) $$($(call parent,$i)_cflags)))
$(foreach i,$(LD_BUILD_COMPONENTS),$(eval export LD_COMPONENT_$(i)_COMPILE_CXX = $$(COMPILER_CXX) $$($(call parent,$i)_cflags)))

lameduke-reference-config: $(obj)/configuration.json
$(obj)/configuration.json: lameduke-reference-force | $(ldreference_obj)
	"$(PYTHON)" -B tools/lameduke/build_metadata.py --configure
$(foreach i,$(LD_BUILD_COMPONENTS),$(call expandobjs,$i)): $(obj)/configuration.json
cleanlameduke-reference:
	"$(PYTHON)" -B tools/lameduke/build_metadata.py --clean

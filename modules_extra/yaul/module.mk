# Yaul (libyaul 0.3.1) components for SaturnRingLib. See README.md.
#
# In the project makefile:
#   MODULES_EXTRA   = yaul
#   YAUL_COMPONENTS = gamemath bcl tga          (the default)

YAUL_DIR := $(SDK_ROOT)/../modules_extra/yaul

YAUL_COMPONENTS ?= gamemath bcl tga
YAUL_SUPPORTED  := gamemath bcl tga crc prng fiber menu

ifneq ($(filter mic3d,$(YAUL_COMPONENTS)),)
$(error yaul: mic3d is not part of this module yet (it needs an SGL back end, see README.md))
endif

YAUL_UNKNOWN := $(filter-out $(YAUL_SUPPORTED),$(YAUL_COMPONENTS))
ifneq ($(strip $(YAUL_UNKNOWN)),)
$(error yaul: unknown YAUL_COMPONENTS: $(YAUL_UNKNOWN) (supported: $(YAUL_SUPPORTED)))
endif

# fiber.c calls uint32_pow2_round_next() from gamemath
# Separate variable: a += on YAUL_COMPONENTS would be ignored when that comes from the command line.
YAUL_SELECTED := $(sort $(YAUL_COMPONENTS) $(if $(filter fiber,$(YAUL_COMPONENTS)),gamemath))

YAUL_SOURCES := $(foreach c,$(YAUL_SELECTED),$(wildcard $(YAUL_DIR)/src/$(c)/*.c $(YAUL_DIR)/src/$(c)/*.cxx $(YAUL_DIR)/src/$(c)/*.sx))
# Same suffix rules as shared.mk MODULE_OBJECTS, so the target-specific CCFLAGS below apply to these objects.
YAUL_OBJECTS := $(patsubst %.sx,%.o,$(patsubst %.cxx,%.o,$(patsubst %.c,%.o,$(YAUL_SOURCES))))

MODULE_SOURCES += $(YAUL_SOURCES)

$(YAUL_OBJECTS): CCFLAGS += -include $(YAUL_DIR)/private/prelude.h -DYAUL_SRL_MODULE_BUILD

# Negative test, run by hand: make yaul_guard_test
YAUL_GUARD_TEST := $(YAUL_DIR)/tests/guard_test.c
YAUL_GUARD_CALLS = $(shell grep -c '^ *cpu_' $(YAUL_GUARD_TEST))

.PHONY: yaul_guard_test
# Each cpu_* call in guard_test.c must fail with "is unavailable"; any other compiler error is a real failure.
yaul_guard_test:
	@mkdir -p $(BUILD_DROP)
	@status=0; \
	for lang in c c++; do \
		if [ $$lang = c ]; then std=-std=c2x; else std=-std=c++23; fi; \
		log="$(BUILD_DROP)/yaul_guard_test_$$lang.log"; \
		if $(CC) -x $$lang $(YAUL_GUARD_TEST) $(CCFLAGS) $$std -fsyntax-only > "$$log" 2>&1; then \
			echo "yaul_guard_test ($$lang): FAIL, guard_test.c compiled"; status=1; \
		else \
			found=$$(grep -c "is unavailable: " "$$log"); \
			others=$$(grep "error: " "$$log" | grep -vc "is unavailable: "); \
			if [ "$$found" -eq $(YAUL_GUARD_CALLS) ] && [ "$$others" -eq 0 ]; then \
				echo "yaul_guard_test ($$lang): PASS, $$found of $(YAUL_GUARD_CALLS) calls rejected"; \
			elif [ "$$found" -eq 0 ] && [ "$$others" -eq 0 ]; then \
				echo "yaul_guard_test ($$lang): FAIL, no compiler errors, $(CC) did not run? (see $$log)"; status=1; \
			else \
				echo "yaul_guard_test ($$lang): FAIL, $$found of $(YAUL_GUARD_CALLS) calls rejected, $$others other errors (see $$log)"; status=1; \
			fi; \
		fi; \
	done; \
	exit $$status

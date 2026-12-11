include ../cross.mk
BUILD ?= ../../../build

$(BUILD)/policytest: policytest.cpp
	@mkdir -p $(BUILD)
	$(CROSS_CXX) -O2 -Wall -Wextra -Wno-unused-parameter $(HAIKU_INC) $< \
		$(HAIKU_LDFLAGS) -lnetwork -lgcc_s -o $@

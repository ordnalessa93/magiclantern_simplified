# define the module name - make sure name is max 8 characters
MODULE_NAME = mautoiso
MODULE_OBJS = $(BUILD_DIR)/mautoiso.o
TOP_DIR = ../..
MODULE_CFLAGS += -DCONFIG_5D2=1

# include modules environment
include $(TOP_DIR)/modules/Makefile
.DEFAULT_GOAL := $(BUILD_DIR)/module_complete

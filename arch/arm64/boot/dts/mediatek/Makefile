# SPDX-License-Identifier: GPL-2.0

# for the include dt-bindings header files in the kernel_device_modules-X.Y
# common, for include/dt-bindings
DTC_INCLUDE += $(DEVICE_MODULES_PATH)/include
# arm64
DTC_INCLUDE += $(DEVICE_MODULES_PATH)/arch/$(SRCARCH)/boot/dts $(DEVICE_MODULES_PATH)/arch/$(SRCARCH)/boot/dts/mediatek

# for cust.dtsi
#DTC_INCLUDE += $(DEVICE_MODULES_REL_PATH)/arch/$(SRCARCH)/boot/dts
DTC_INCLUDE += $(dir $(obj))

# for devicetree overlay
DTC_FLAGS += -@

# REDMI Turbo 5 Max (dash)
#
# mt6991.dts is one self-contained base tree the bootloader consumes as
# mt6991.dtb. dash.dtso is the board overlay compiled to dash.dtbo and
# packaged into dtbo.img, which the bootloader applies on top of the base.
dtb-$(CONFIG_ARCH_MEDIATEK) += mt6991.dtb

# dash.dtso is compiled through the %.dtbo rule; listing it in dtb-y is how
# the kernel's dts Makefile picks up extra blobs to build.
dtb-$(CONFIG_ARCH_MEDIATEK) += dash.dtbo

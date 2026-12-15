# dash: ship the DTBO the Kleaf kernel build emits as an A/B radio image.
#
# The bootloader on this device (MTK lk, load_dtbo_buffer() in
# app/mt_boot/fdt_op.c) does not just read the dt_table_header: when the
# dtbo partition is under its security policy it first runs
# sec_img_auth_init() on the partition, which expects the MediaTek "cert1"
# blob right after the dtbo table. Without it lk fails to load the overlay
# and the kernel boots with the bare base DTB, which panics on this device.
#
# So build the image as:
#   [ dtbo table emitted by Kleaf ][ 1 byte pad ][ MTK cert1 ]
# i.e. the stock layout (159824 bytes), only without the AVB footer that
# build/make's INSTALLED_DTBOIMAGE_TARGET path (BOARD_KERNEL_SEPARATED_DTBO)
# would add - the bootloader rejects that signed/padded variant.
#
# dtbo/mtk-cert1.bin was extracted verbatim from the stock dtbo.img shipped
# with OS3.0.304.0.WPLMIXM; it signs the stock overlay, which the Kleaf build
# reproduces byte for byte. If dash.dtso ever changes, this blob has to be
# re-signed with MediaTek's key, otherwise lk will refuse the overlay.

ifeq ($(TARGET_DEVICE),dash)

DTBO_MTK_CERT1 := $(TARGET_DEVICE_DIR)/dtbo/mtk-cert1.bin

INSTALLED_RADIOIMAGE_TARGET += $(PRODUCT_OUT)/dtbo.img
$(PRODUCT_OUT)/dtbo.img: $(TARGET_PREBUILT_INT_KERNEL) $(DTBO_MTK_CERT1)
	@mkdir -p $(dir $@)
	$(hide) cp $(KERNEL_OUT)/dtbo.img $@
	$(hide) cat $(DTBO_MTK_CERT1) >> $@

.PHONY: dtboimage
dtboimage: $(PRODUCT_OUT)/dtbo.img

endif

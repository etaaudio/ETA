# The Core Audio plug-in (design items 34, 35). Included by mac/Makefile.
DRIVER_SRC  := Driver/ETADriver.c $(COMMON)/eta_timeline.c
DRIVER_DEPS := $(DRIVER_SRC) Driver/Info.plist Driver/build.mk Shared/eta_shm.h Shared/eta_xpc.h $(wildcard $(COMMON)/*.h)
DRIVER_LIBS := -framework CoreFoundation -framework CoreAudio

driver: $(OUT)/ETA.driver

$(OUT)/ETA.driver: $(DRIVER_DEPS)
	rm -rf $@
	mkdir -p $@/Contents/MacOS
	cp Driver/Info.plist $@/Contents/Info.plist
	$(CC) $(CFLAGS) -fvisibility=hidden -bundle $(DRIVER_SRC) $(DRIVER_LIBS) -o $@/Contents/MacOS/ETA
	rm -rf $(OUT)/ETA.dSYM; [ ! -d $@/Contents/MacOS/ETA.dSYM ] || mv $@/Contents/MacOS/ETA.dSYM $(OUT)/   # debug symbols stay out of the bundle
	codesign --force -s - $@

# Property, format, IO and timeline tests without coreaudiod (tests/test_driver.c).
test-driver: $(OUT)/test_driver
	$(OUT)/test_driver

$(OUT)/test_driver: ../tests/test_driver.c $(DRIVER_DEPS)
	mkdir -p $(OUT)
	$(CC) $(CFLAGS) -DETA_DRIVER_TEST -fsanitize=address,undefined -fno-sanitize-recover=all \
		../tests/test_driver.c $(DRIVER_SRC) $(DRIVER_LIBS) -o $@

.PHONY: test-driver

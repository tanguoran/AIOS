AIOS_CORE_VERSION = 0.0.6
AIOS_CORE_SITE = $(BR2_EXTERNAL_AIOS_PATH)/src
AIOS_CORE_SITE_METHOD = local
AIOS_CORE_DEPENDENCIES = libcurl json-for-modern-cpp ca-certificates

define AIOS_CORE_BUILD_CMDS
	$(TARGET_MAKE_ENV) $(MAKE) -C $(@D) $(TARGET_CONFIGURE_OPTS) \
		SQLITE_DIR="$(BR2_EXTERNAL_AIOS_PATH)/.cache/sqlite" \
		CXXFLAGS="$(TARGET_CXXFLAGS) -fno-exceptions -fno-rtti" OUT=$(@D) guest
endef

define AIOS_CORE_INSTALL_TARGET_CMDS
	$(INSTALL) -D -m 0755 $(@D)/aios-core $(TARGET_DIR)/usr/bin/aios-core
	$(INSTALL) -D -m 0755 $(@D)/aios-files $(TARGET_DIR)/usr/bin/aios-files
	$(INSTALL) -D -m 0755 $(@D)/aios-shell $(TARGET_DIR)/usr/bin/aios-shell
	$(INSTALL) -D -m 0755 $(@D)/aios-canvas $(TARGET_DIR)/usr/bin/aios-canvas
	$(INSTALL) -D -m 0755 $(@D)/aios-protocol $(TARGET_DIR)/usr/bin/aios-protocol
	$(INSTALL) -D -m 0644 $(BR2_EXTERNAL_AIOS_PATH)/build/native-assets/media.bin $(TARGET_DIR)/usr/share/aios/media.bin
	$(INSTALL) -D -m 0644 $(BR2_EXTERNAL_AIOS_PATH)/build/native-assets/type.bin $(TARGET_DIR)/usr/share/aios/type.bin
	$(INSTALL) -D -m 0644 $(BR2_EXTERNAL_AIOS_PATH)/build/native-assets/ime.bin $(TARGET_DIR)/usr/share/aios/ime.bin
	$(INSTALL) -D -m 0644 $(BR2_EXTERNAL_AIOS_PATH)/build/native-assets/INPUT-NOTICES.txt $(TARGET_DIR)/usr/share/aios/INPUT-NOTICES.txt
endef

$(eval $(generic-package))

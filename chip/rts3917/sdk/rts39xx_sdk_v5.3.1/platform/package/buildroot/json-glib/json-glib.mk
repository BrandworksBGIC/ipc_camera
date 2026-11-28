################################################################################
#
# 1.iptables
#
################################################################################

# Purge useless binaries from target
define JSON_GLIB_REMOVE_DEV_FILES
	rm -f $(addprefix $(TARGET_DIR)/usr/bin/,json-glib-format json-glib-validate)
endef

JSON_GLIB_POST_INSTALL_TARGET_HOOKS += JSON_GLIB_REMOVE_DEV_FILES

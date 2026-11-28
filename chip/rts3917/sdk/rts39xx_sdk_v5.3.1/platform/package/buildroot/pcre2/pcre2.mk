################################################################################
#
# 1.iptables
#
################################################################################

# Purge useless binaries from target
define PCRE2_REMOVE_DEV_FILES
      rm -f $(addprefix $(TARGET_DIR)/usr/bin/,pcre2grep pcre2test)
      rm -f $(addprefix $(TARGET_DIR)/usr/lib/,libpcre2-posix.*)
endef

PCRE2_POST_INSTALL_TARGET_HOOKS += PCRE2_REMOVE_DEV_FILES


################################################################################
#
# 1.iptables
#
################################################################################

# Purge useless binaries from target
define PCRE_REMOVE_DEV_FILES
      rm -f $(addprefix $(TARGET_DIR)/usr/bin/,pcregrep pcretest)
      rm -f $(addprefix $(TARGET_DIR)/usr/lib/,libpcre-posix.*)
endef

PCRE_POST_INSTALL_TARGET_HOOKS += PCRE_REMOVE_DEV_FILES


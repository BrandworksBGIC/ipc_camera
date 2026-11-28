################################################################################
#
# 1.iptables
#
################################################################################

LIBGLIB2_CONF_OPTS += \
	-Dnls=disabled \
	-Dxattr=false \
	-Dman=false \
	-Dsystemtap=false \
	-Ddtrace=false

define LIBGLIB2_REMOVE_FILES
	rm -rf $(addprefix $(TARGET_DIR)/usr/share/,gettext glib-2.0 dbus-1)
	rm -rf $(addprefix $(TARGET_DIR)/usr/lib/,gio)
	rm -f $(addprefix $(TARGET_DIR)/usr/libexec/,gio-launch-desktop)
	rm -f $(addprefix $(TARGET_DIR)/usr/bin/,gdbus gapplication gio gio-querymodules gresource)
	rm -f $(addprefix $(TARGET_DIR)/usr/bin/,gsettings gettext gettext.sh)
	rm -f $(addprefix $(TARGET_DIR)/usr/bin/,gi-compile-repository gi-decompile-typelib gi-inspect-typelib)
	rm -f $(addprefix $(TARGET_DIR)/usr/lib/,libgirepository-2.0.*)
endef

LIBGLIB2_POST_INSTALL_TARGET_HOOKS += LIBGLIB2_REMOVE_FILES

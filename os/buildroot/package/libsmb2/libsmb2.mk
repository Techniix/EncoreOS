################################################################################
#
# libsmb2: SMB2/3 client library (listing a server's shared folders)
#
################################################################################

LIBSMB2_VERSION = libsmb2-7.0.0
LIBSMB2_SITE = $(call github,sahlberg,libsmb2,$(LIBSMB2_VERSION))
LIBSMB2_LICENSE = LGPL-2.1+
LIBSMB2_LICENSE_FILES = COPYING
LIBSMB2_INSTALL_STAGING = YES
# NTLM only: no Kerberos, QUIC, RDMA or the separate DCE/RPC library
LIBSMB2_CONF_OPTS = -DENABLE_LIBKRB5=OFF -DENABLE_GSSAPI=OFF -DENABLE_LIBQUIC=OFF \
	-DENABLE_RDMA=OFF -DENABLE_LIBDCERPC=OFF -DENABLE_UTILS=OFF -DENABLE_EXAMPLES=OFF \
	-DBUILD_SHARED_LIBS=ON

$(eval $(cmake-package))

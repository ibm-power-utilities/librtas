ACLOCAL_AMFLAGS = -I m4

EXTRA_DIST = README COPYING.LESSER
EXTRA_DIST += doc/doxygen.rtas doc/doxygen.rtasevent Changelog
EXTRA_DIST += tools/check-exported-symbols
EXTRA_DIST += data/leaked-symbols/librtas.txt data/leaked-symbols/librtasevent.txt

docdir = $(datadir)/doc/@PACKAGE@
doc_DATA = README COPYING.LESSER

bin_PROGRAMS=
lib_LTLIBRARIES=
man_MANS=
noinst_HEADERS=
library_include_HEADERS=

AM_CFLAGS = @cc_std_flags@ @cc_opt_flags@ @cc_warn_flags@
AM_CPPFLAGS = -I$(top_srcdir)/librtas_src/ -I$(top_srcdir)/librtasevent_src/

library_includedir=$(includedir)

# See "Updating library version information" in the libtool manual for
# how to maintain these values. They are *not* tied to the release
# number.
LIBRTAS_CURRENT = 2
LIBRTAS_REVISION = 0
LIBRTAS_AGE = 0
LIBRTAS_LIBRARY_VERSION = $(LIBRTAS_CURRENT):$(LIBRTAS_REVISION):$(LIBRTAS_AGE)

lib_LTLIBRARIES += librtas.la
librtas_la_LDFLAGS = -version-info $(LIBRTAS_LIBRARY_VERSION) -lpthread
librtas_la_SOURCES = \
	librtas_src/indices.c \
	librtas_src/ofdt.c \
	librtas_src/physical-attestation.c \
	librtas_src/platform-dump.c \
	librtas_src/syscall_calls.c \
	librtas_src/syscall_rmo.c \
	librtas_src/sysparm.c \
	librtas_src/vpd.c

library_include_HEADERS += librtas_src/librtas.h
noinst_HEADERS += \
	librtas_src/internal.h \
	librtas_src/papr-miscdev.h \
	librtas_src/papr-sysparm.h \
	librtas_src/papr-vpd.h \
	librtas_src/papr-platform-dump.h \
	librtas_src/papr-indices.h \
	librtas_src/papr-physical-attestation.h

# See "Updating library version information" in the libtool manual for
# how to maintain these values. They are *not* tied to the release
# number.
LIBRTASEVENT_CURRENT = 2
LIBRTASEVENT_REVISION = 0
LIBRTASEVENT_AGE = 0
LIBRTASEVENT_LIBRARY_VERSION = $(LIBRTASEVENT_CURRENT):$(LIBRTASEVENT_REVISION):$(LIBRTASEVENT_AGE)

lib_LTLIBRARIES += librtasevent.la
librtasevent_la_LDFLAGS = -version-info $(LIBRTASEVENT_LIBRARY_VERSION)
librtasevent_la_SOURCES = \
	librtasevent_src/get_rtas_event.c \
	librtasevent_src/print_rtas_event.c \
	librtasevent_src/rtas_cpu.c \
	librtasevent_src/rtas_dump.c \
	librtasevent_src/rtas_epow.c \
	librtasevent_src/rtas_io.c \
	librtasevent_src/rtas_lri.c \
	librtasevent_src/rtas_mem.c \
	librtasevent_src/rtas_post.c \
	librtasevent_src/rtas_sp.c \
	librtasevent_src/rtas_srcfru.c \
	librtasevent_src/rtas_v6_misc.c \
	librtasevent_src/rtas_vend.c \
	librtasevent_src/rtas_hotplug.c

library_include_HEADERS += \
	librtasevent_src/librtasevent.h \
	librtasevent_src/librtasevent_v4.h \
	librtasevent_src/librtasevent_v6.h

noinst_HEADERS += librtasevent_src/rtas_event.h \
	librtasevent_src/rtas_src_codes.c

if ENABLE_TESTS

check_PROGRAMS = tests/link_librtas tests/dlopen_librtas tests/rtas_set_debug \
	tests/librtasevent_parse

tests_link_librtas_LDADD = librtas.la $(CMOCKA_LIBS)

tests_dlopen_librtas_LDADD = $(CMOCKA_LIBS)

tests_rtas_set_debug_LDADD = librtas.la $(CMOCKA_LIBS)

tests_librtasevent_parse_LDADD = librtasevent.la $(CMOCKA_LIBS)

TESTS = $(check_PROGRAMS)

endif # ENABLE_TESTS

abixml_dir = $(srcdir)/data/abixml
librtas_abi_xml = $(abixml_dir)/librtas/$(host_cpu)-$(host_os).xml
librtasevent_abi_xml = $(abixml_dir)/librtasevent/$(host_cpu)-$(host_os).xml

librtas_dso = $(builddir)/.libs/librtas.so
librtasevent_dso = $(builddir)/.libs/librtasevent.so

# Automake allows Make conditionals through if they're not in the first column.
 ifdef cmd_abidiff
abidiff_opts = --no-default-suppression
.PHONY: abi-check librtas-abi-check librtasevent-abi-check
abi-check: librtas-abi-check librtasevent-abi-check
librtas-abi-check: librtas.la
	if test -f $(librtas_abi_xml) ; then \
		$(cmd_abidiff) $(abidiff_opts) $(librtas_abi_xml) $(librtas_dso) ; \
	else \
		printf "librtas ABI check skipped, %s not present\n" $(librtas_abi_xml) ; \
	fi
librtasevent-abi-check: librtasevent.la
	if test -f $(librtasevent_abi_xml) ; then \
		$(cmd_abidiff) $(abidiff_opts) $(librtasevent_abi_xml) $(librtasevent_dso) ; \
	else \
		printf "librtasevent ABI check skipped, %s not present\n" $(librtasevent_abi_xml) ; \
	fi
 endif # cmd_abidiff

# Fail if a library exports a symbol that is not declared in an installed
# header, other than the known leaks listed in data/leaked-symbols/.
librtas_headers = $(srcdir)/librtas_src/librtas.h
librtasevent_headers = $(srcdir)/librtasevent_src/librtasevent.h \
	$(srcdir)/librtasevent_src/librtasevent_v4.h \
	$(srcdir)/librtasevent_src/librtasevent_v6.h

.PHONY: symbol-check librtas-symbol-check librtasevent-symbol-check
symbol-check: librtas-symbol-check librtasevent-symbol-check
librtas-symbol-check: librtas.la
	NM="$(NM)" $(srcdir)/tools/check-exported-symbols \
		$(srcdir)/data/leaked-symbols/librtas.txt \
		$(librtas_dso) $(librtas_headers)
librtasevent-symbol-check: librtasevent.la
	NM="$(NM)" $(srcdir)/tools/check-exported-symbols \
		$(srcdir)/data/leaked-symbols/librtasevent.txt \
		$(librtasevent_dso) $(librtasevent_headers)

# API documentation (not part of "all"). Doxygen is run from $(srcdir)
# because the configs use relative paths, and the output is redirected to the
# build directory so the source tree is never written to. Pass
# doxygen_warn_as_error=YES to fail on any Doxygen warning.
 ifdef cmd_doxygen
doxygen_warn_as_error = NO
.PHONY: doc librtas-doc librtasevent-doc
doc: librtas-doc librtasevent-doc
librtas-doc:
	$(MKDIR_P) $(abs_builddir)/doc/librtas
	cd $(srcdir) && { cat doc/doxygen.rtas ; \
		printf 'OUTPUT_DIRECTORY = %s\nWARN_AS_ERROR = %s\n' \
			$(abs_builddir)/doc/librtas $(doxygen_warn_as_error) ; \
		} | $(cmd_doxygen) -
librtasevent-doc:
	$(MKDIR_P) $(abs_builddir)/doc/librtasevent
	cd $(srcdir) && { cat doc/doxygen.rtasevent ; \
		printf 'OUTPUT_DIRECTORY = %s\nWARN_AS_ERROR = %s\n' \
			$(abs_builddir)/doc/librtasevent $(doxygen_warn_as_error) ; \
		} | $(cmd_doxygen) -
 else
# "doc" is also a directory in $(srcdir), so without this rule make would
# report it as up to date and silently do nothing.
.PHONY: doc
doc:
	@echo "doxygen was not found by configure, cannot build the documentation" >&2 ; \
	exit 1
 endif # cmd_doxygen

clean-local:
	rm -rf $(builddir)/doc/librtas $(builddir)/doc/librtasevent

noinst_LTLIBRARIES = libtasmota2wbcore.la
libtasmota2wbcore_la_SOURCES = Bridge.cpp Bridge.h Settings.cpp Settings.h \
    TasmotaDevice.cpp TasmotaDevice.h Sensors.cpp JsonUtils.cpp JsonUtils.h stdafx.h
libtasmota2wbcore_la_LIBADD = $(top_builddir)/libs/libwb/libwb.la $(top_builddir)/libs/libutils/libutils.la

bin_PROGRAMS = tasmota2wb
tasmota2wb_SOURCES = tasmota2wb.cpp MqttConnection.cpp MqttConnection.h
tasmota2wb_LDADD = libtasmota2wbcore.la -lmosquittopp -lmosquitto -lpthread

check_PROGRAMS = unit_tests
TESTS = $(check_PROGRAMS)
unit_tests_SOURCES = unit_tests.cpp
unit_tests_CPPFLAGS = "-DDEFAULT_CONFIG=\"$(abs_top_srcdir)/tasmota2wb.json\""
unit_tests_LDADD = libtasmota2wbcore.la -lpthread

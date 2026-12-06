QT += core gui qml quick quickcontrols2 testlib dbus
CONFIG += c++17 testcase
TARGET = omakord_tests
TEMPLATE = app

INCLUDEPATH += ../src

HEADERS += \
    ../src/backend.h \
    ../src/exportmanager.h \
    ../src/filepicker.h \
    ../src/notemodel.h \
    ../src/portalfilepicker.h \
    ../src/theme.h \
    ../src/translator.h \
    ../src/workerclient.h

SOURCES += \
    omakord_tests.cpp \
    ../src/backend.cpp \
    ../src/exportmanager.cpp \
    ../src/notemodel.cpp \
    ../src/portalfilepicker.cpp \
    ../src/theme.cpp \
    ../src/translator.cpp \
    ../src/workerclient.cpp

RESOURCES += ../src/resources.qrc

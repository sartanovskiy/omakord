QT += core gui qml quick quickcontrols2 dbus

CONFIG += c++17 release
TARGET = omakord
TEMPLATE = app

HEADERS += \
    src/backend.h \
    src/exportmanager.h \
    src/filepicker.h \
    src/notemodel.h \
    src/portalfilepicker.h \
    src/theme.h \
    src/translator.h \
    src/workerclient.h

SOURCES += \
    src/main.cpp \
    src/backend.cpp \
    src/exportmanager.cpp \
    src/notemodel.cpp \
    src/portalfilepicker.cpp \
    src/theme.cpp \
    src/translator.cpp \
    src/workerclient.cpp

RESOURCES += src/resources.qrc

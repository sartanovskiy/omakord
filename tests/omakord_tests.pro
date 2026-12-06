QT += core gui qml quick quickcontrols2 testlib dbus
CONFIG += c++17 testcase
QMAKE_CXXFLAGS += -Wall -Wextra
TARGET = omakord_tests
TEMPLATE = app
LIBS += -lasound

INCLUDEPATH += ../src

HEADERS += \
    ../src/audiocapture.h \
    ../src/backend.h \
    ../src/exportmanager.h \
    ../src/filepicker.h \
    ../src/liveanalyzer.h \
    ../src/midiengine.h \
    ../src/notemodel.h \
    ../src/portalfilepicker.h \
    ../src/synthplayer.h \
    ../src/theme.h \
    ../src/translator.h \
    ../src/workerclient.h

SOURCES += \
    omakord_tests.cpp \
    ../src/audiocapture.cpp \
    ../src/backend.cpp \
    ../src/exportmanager.cpp \
    ../src/liveanalyzer.cpp \
    ../src/midiengine.cpp \
    ../src/notemodel.cpp \
    ../src/portalfilepicker.cpp \
    ../src/synthplayer.cpp \
    ../src/theme.cpp \
    ../src/translator.cpp \
    ../src/workerclient.cpp

RESOURCES += ../src/resources.qrc

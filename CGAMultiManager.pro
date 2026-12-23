QT += core gui network

greaterThan(QT_MAJOR_VERSION, 4): QT += widgets

TARGET = CGAMultiManager
TEMPLATE = app
CONFIG += c++11
CONFIG -= app_bundle

DEFINES += QT_DEPRECATED_WARNINGS

SOURCES += \
    main.cpp \
    managerwindow.cpp \
    cgahub.cpp \
    widgets.cpp

HEADERS += \
    managerwindow.h \
    cgahub.h \
    cgadata.h \
    widgets.h

DISTFILES += \
    使用说明.txt \
    编译.bat

msvc: QMAKE_CXXFLAGS += /utf-8
win32: VERSION = 1.1.0.0
win32: RC_ICONS = CGAMultiManager.ico

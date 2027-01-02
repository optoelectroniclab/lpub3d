# Tests of the units that do not depend on the application:
#   qmake6 unittests.pro && make && ./unittests
QT       += testlib gui
CONFIG   += c++17 console testcase
CONFIG   -= app_bundle debug_and_release
TARGET    = unittests
INCLUDEPATH += ../../../mainApp
HEADERS  += ../../../mainApp/submodelpages.h ../../../mainApp/imageoutline.h ../../../mainApp/pageshapes.h
SOURCES  += tst_submodelpages.cpp ../../../mainApp/submodelpages.cpp ../../../mainApp/imageoutline.cpp ../../../mainApp/pageshapes.cpp

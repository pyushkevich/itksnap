# Tests of pieces of the Qt GUI that do not run ITK-SNAP itself. This file is
# included by Testing/SnapTesting.cmake after UnitTests.cmake, when the Qt GUI is
# built, so paths are relative to the top of the source tree.

SNAP_ADD_TEST_DRIVER(itksnap_qt_tests
  TESTS
    Testing/GUI/Qt/TestTranslationLocale.cxx
  SOURCES
    GUI/Qt/Components/QtTranslationLocale.cxx
  LIBS Qt6::Core)
IF(APPLE)
  # For QtTranslationLocale.cxx
  TARGET_LINK_LIBRARIES(itksnap_qt_tests "-framework CoreFoundation")
ENDIF(APPLE)

# Test: the UI language follows the user's preferred languages, not the region (#210)
add_test(NAME TestTranslationLocale COMMAND itksnap_qt_tests TestTranslationLocale)

#--------------------------------------------------------------------------------
# Programs that are built with the tests but are run by hand
#--------------------------------------------------------------------------------

# Orientation widget test
SET(TEST_ORIENTATION_WIDGET_HEADERS
  GUI/Renderer/OrientationWidget/Test_OrientationWidget/OrientationWidgetGUI.h
)

SET(TEST_ORIENTATION_WIDGET_CXX
  GUI/Renderer/OrientationWidget/Test_OrientationWidget/OrientationWidgetGUI.cxx
  GUI/Renderer/OrientationWidget/Test_OrientationWidget/main.cxx
)

QT6_WRAP_UI(UI_ORIENTATION_WIDGET_SRCS
  GUI/Renderer/OrientationWidget/Test_OrientationWidget/OrientationWidgetGUI.ui)
QT6_WRAP_CPP(MOC_ORIENTATION_WIDGET_SRCS
  GUI/Renderer/OrientationWidget/Test_OrientationWidget/OrientationWidgetGUI.h)

ADD_EXECUTABLE(Test_OrientationWidget
  ${TEST_ORIENTATION_WIDGET_CXX} ${TEST_ORIENTATION_WIDGET_HEADERS}
  ${UI_ORIENTATION_WIDGET_SRCS} ${MOC_ORIENTATION_WIDGET_SRCS}
)

TARGET_LINK_LIBRARIES(Test_OrientationWidget
  ${SNAP_INTERNAL_LIBS}
  ${SNAP_EXTERNAL_LIBS}
)

TARGET_INCLUDE_DIRECTORIES(Test_OrientationWidget PUBLIC ${SNAP_INCLUDE_DIRS})

# SSH tunnel test
SET(SSH_TUNNEL_TEST_CXX
  Testing/GUI/Qt/SSHTunnelTest/main.cxx
)

ADD_EXECUTABLE(ssh_tunnel_test
  ${SSH_TUNNEL_TEST_CXX} ${MOC_SSH_TUNNEL_TEST_SRCS}
)

TARGET_LINK_LIBRARIES(ssh_tunnel_test
  ${SNAP_INTERNAL_LIBS}
  ${SNAP_EXTERNAL_LIBS}
)

TARGET_INCLUDE_DIRECTORIES(ssh_tunnel_test PUBLIC ${SNAP_INCLUDE_DIRS})

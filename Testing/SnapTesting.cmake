#--------------------------------------------------------------------------------
# Tests and testing-related executables
#--------------------------------------------------------------------------------
#
# This file is included by the top-level CMakeLists.txt. The tests themselves
# are in the files next to this one:
#
#   UnitTests.cmake    test programs of their own (logic and models, no Qt)
#   QtTests.cmake      test programs of their own for pieces of the Qt GUI
#   RemoteTests.cmake  images and workspaces at remote URLs
#   GUITests.cmake     ITK-SNAP run with a test script, and itksnap-wt
#
# QtTests.cmake and GUITests.cmake are only used when SNAP_BUILD_QT_GUI is on,
# and RemoteTests.cmake only when SNAP_WITH_SSH and SNAP_WITH_REMOTE_IO are on.
#
# They are included, not added as subdirectories, so paths in them are relative
# to the top of the source tree and all the tests are in one directory scope.

ENABLE_TESTING()

# Acceleration factor for GUI tests
SET(SNAP_GUI_TEST_ACCEL "1.0" CACHE STRING
    "Acceleration factor for GUI tests, use <1 on VMS and slow machines")
MARK_AS_ADVANCED(SNAP_GUI_TEST_ACCEL)

# Qt platform plugin for GUI tests (sets QT_QPA_PLATFORM). Empty means the
# default platform, which shows windows on the desktop. Use "offscreen" to run
# the GUI tests without any windows, so the desktop stays usable while they run.
SET(SNAP_GUI_TEST_QT_PLATFORM "" CACHE STRING
    "Qt platform for GUI tests (e.g. offscreen); empty for the default platform")
SET_PROPERTY(CACHE SNAP_GUI_TEST_QT_PLATFORM PROPERTY STRINGS "" offscreen minimal)
MARK_AS_ADVANCED(SNAP_GUI_TEST_QT_PLATFORM)

SET(TESTDATA_DIR "${SNAP_SOURCE_DIR}/Testing/TestData")
set(TEMP ${SNAP_BINARY_DIR}/Testing/Temporary)

INCLUDE(${CMAKE_CURRENT_LIST_DIR}/UnitTests.cmake)
IF(SNAP_WITH_SSH AND SNAP_WITH_REMOTE_IO)
  INCLUDE(${CMAKE_CURRENT_LIST_DIR}/RemoteTests.cmake)
ENDIF()
IF(SNAP_BUILD_QT_GUI)
  INCLUDE(${CMAKE_CURRENT_LIST_DIR}/QtTests.cmake)
  INCLUDE(${CMAKE_CURRENT_LIST_DIR}/GUITests.cmake)
ENDIF()

# On Windows, let every test find the Qt and VTK DLLs by prepending their
# directories to the inherited PATH (this must follow all ADD_TEST calls)
IF(WIN32 AND NOT CMAKE_VERSION VERSION_LESS 3.22)
  GET_PROPERTY(SNAP_ALL_TESTS DIRECTORY PROPERTY TESTS)
  IF(SNAP_BUILD_QT_GUI)
    FILE(TO_NATIVE_PATH ${QT_BINARY_DIR} QT_BINARY_DIR_NATIVE)
    SET_PROPERTY(TEST ${SNAP_ALL_TESTS} APPEND PROPERTY ENVIRONMENT_MODIFICATION
      "PATH=path_list_prepend:${QT_BINARY_DIR_NATIVE}")
  ENDIF()
  SET_PROPERTY(TEST ${SNAP_ALL_TESTS} APPEND PROPERTY ENVIRONMENT_MODIFICATION
    "PATH=path_list_prepend:$<TARGET_FILE_DIR:VTK::CommonCore>")
ENDIF()

INCLUDE(CTest)

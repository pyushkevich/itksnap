# Tests that run ITK-SNAP with a test script (Testing/GUI/Qt/Scripts), and the
# tests of itksnap-wt. This file is included by Testing/SnapTesting.cmake after
# RemoteTests.cmake, so paths are relative to the top of the source tree.

# The list of Qt animated GUI tests
SET(GUI_TESTS
  Workspace
  DropDicomFolder
  CloseWithMouseEvent
  NaNs
  4DContinuousRendering
  DiffSpace
  EdgeAttraction
  EchoCartesianDicomLoading
  DicomSeriesSelection
  LabelSmoothing
  PreferencesDialog
  ProbeIntensity
  RegionCompetition
  RandomForest
  RandomForestBailOut
  SnakeClassificationNavigation
  MeshImport
  MeshWorkspace
  SegmentationMesh
  4DReplayWithMeshUpdate
  VolumeRendering
  Reloading
  SegmentationSwitching
  SegmentationAutosave
  SliceIndexRange
  AnnotationReferenceSpace
  4DToMC
  MCTo4D
  DeformationGrid
  ZoomToFitCycle
  CursorNavigation
  ShortcutsWindow
  ZoomInOut
  FreeRotationSegmentation
  LabelPickingClicks
  OptionClickCursor
  MouseZoomPan
  MouseThumbnails
  MousePolygon
  MouseAnnotation
  MouseROI
  MouseRegistration
  MouseWheel
  MouseWheelComponents
  SnakeROIPanel
  ReloadSegmentation
  AdaptiveBrush
  RegistrationReslice
  Large2DImages
)

# Add a GUI test that runs the script test_<GUI_TEST>.js. Any extra arguments
# are passed on to ITK-SNAP, e.g. images to load from the command line. When
# SNAP_GUI_TEST_LAUNCHER is set, ITK-SNAP is run through that command.
FUNCTION(ADD_SNAP_GUI_TEST GUI_TEST)

  # Add the test
  IF(SNAP_GUI_TEST_LAUNCHER)
    SET(snap_exe $<TARGET_FILE:${SNAP_BUNDLE_NAME}>)
  ELSE()
    SET(snap_exe ${SNAP_BUNDLE_NAME})
  ENDIF()
  ADD_TEST(NAME ${GUI_TEST} COMMAND ${SNAP_GUI_TEST_LAUNCHER} ${snap_exe} --test ${GUI_TEST} --testacc ${SNAP_GUI_TEST_ACCEL} --testdir "${TESTDATA_DIR}" --lang en ${ARGN})

  # Set the environment for the test to include Qt
  FILE(TO_NATIVE_PATH ${QT_BINARY_DIR} QT_BINARY_DIR_NATIVE)

  # On Windows with CMake >= 3.22, PATH is set for all tests further below
  IF(WIN32 AND CMAKE_VERSION VERSION_LESS 3.22)
    SET_PROPERTY(TEST ${GUI_TEST} APPEND PROPERTY ENVIRONMENT PATH=${QT_BINARY_DIR_NATIVE})
  ELSEIF(NOT WIN32)
    SET_PROPERTY(TEST ${GUI_TEST} APPEND PROPERTY ENVIRONMENT PATH="${QT_BINARY_DIR_NATIVE}:$ENV{PATH}")
  ENDIF()
  SET_PROPERTY(TEST ${GUI_TEST} PROPERTY TIMEOUT 180)

  # On Windows, Qt sends qWarning() and the other messages of a GUI application
  # to the debugger, so the test log would not say why a test failed
  IF(WIN32)
    SET_PROPERTY(TEST ${GUI_TEST} APPEND PROPERTY ENVIRONMENT QT_FORCE_STDERR_LOGGING=1)
  ENDIF()

  # Optionally run without windows (see SNAP_GUI_TEST_QT_PLATFORM)
  IF(SNAP_GUI_TEST_QT_PLATFORM)
    SET_PROPERTY(TEST ${GUI_TEST} APPEND PROPERTY ENVIRONMENT QT_QPA_PLATFORM=${SNAP_GUI_TEST_QT_PLATFORM})
  ENDIF()

ENDFUNCTION()

# Set up a test for each GUI test
FOREACH(GUI_TEST ${GUI_TESTS})
  ADD_SNAP_GUI_TEST(${GUI_TEST})
ENDFOREACH(GUI_TEST)

# Recent files that no longer exist are marked (#314). The test copies an
# image to a scratch folder, opens it and deletes it.
set(_tmpdir "${CMAKE_CURRENT_BINARY_DIR}/Testing/RecentMissingFiles")
file(MAKE_DIRECTORY ${_tmpdir})
ADD_SNAP_GUI_TEST(RecentMissingFiles)
SET_PROPERTY(TEST RecentMissingFiles APPEND PROPERTY ENVIRONMENT SNAP_TEST_TMPDIR=${_tmpdir})

# GUI tests that open data from URLs given on the command line, as a browser
# link would. These require network access and are labelled "Remote".
ADD_SNAP_GUI_TEST(RemoteSaveLayer
  -g "${GITHUB_TESTDATA_URL}/MRIcrop-orig.gipl.gz"
  -s "${GITHUB_TESTDATA_URL}/MRIcrop-seg.gipl.gz")
ADD_SNAP_GUI_TEST(RemoteSaveWorkspace
  -w "${GITHUB_TESTDATA_URL}/MRIcrop-with-mesh.itksnap")
SET_TESTS_PROPERTIES(RemoteSaveLayer RemoteSaveWorkspace PROPERTIES LABELS "Remote")

# Progress shown for a URL loaded from the drop dialog. serve_slowly.py serves
# the test data on a local port, slowly enough to watch the download.
FIND_PACKAGE(Python3 COMPONENTS Interpreter QUIET)
IF(Python3_Interpreter_FOUND)
  SET(SNAP_GUI_TEST_LAUNCHER ${Python3_EXECUTABLE}
    ${SNAP_SOURCE_DIR}/Testing/GUI/Qt/serve_slowly.py ${TESTDATA_DIR} 8917 6 --)
  ADD_SNAP_GUI_TEST(DropRemoteProgress)

  # A URL opened as macOS opens a browser link (a file open event, sent by
  # --test-url). The server refuses the image unless its query arrives intact;
  # the workspace URL has a query, so it does not end in .itksnap
  SET(SNAP_GUI_TEST_LAUNCHER ${Python3_EXECUTABLE}
    ${SNAP_SOURCE_DIR}/Testing/GUI/Qt/serve_slowly.py ${TESTDATA_DIR} 8918 0
    --require-query "token=a%2Fb&x=1" --)
  ADD_SNAP_GUI_TEST(OpenURLEventImage
    --test-url "itksnap-http://127.0.0.1:8918/MRIcrop-orig.gipl.gz?token=a%2Fb&x=1#frag")
  SET(SNAP_GUI_TEST_LAUNCHER ${Python3_EXECUTABLE}
    ${SNAP_SOURCE_DIR}/Testing/GUI/Qt/serve_slowly.py ${TESTDATA_DIR} 8919 0 --)
  ADD_SNAP_GUI_TEST(OpenURLEventWorkspace
    --test-url "itksnap-http://127.0.0.1:8919/MRIcrop-with-mesh.itksnap?token=abc")

  # A workspace URL given with --url, as the URL handler on Windows and Linux
  # passes it, opens with the progress dialog showing during the download
  SET(SNAP_GUI_TEST_LAUNCHER ${Python3_EXECUTABLE}
    ${SNAP_SOURCE_DIR}/Testing/GUI/Qt/serve_slowly.py ${TESTDATA_DIR} 8920 6 --)
  ADD_SNAP_GUI_TEST(URLWorkspaceProgress
    --url "itksnap-http://127.0.0.1:8920/MRIcrop-with-mesh.itksnap")

  # The sample dataset links on the Getting Started page open in the window
  SET(SNAP_GUI_TEST_LAUNCHER ${Python3_EXECUTABLE}
    ${SNAP_SOURCE_DIR}/Testing/GUI/Qt/serve_slowly.py ${TESTDATA_DIR} 8921 0 --)
  ADD_SNAP_GUI_TEST(GettingStartedLinks)

  IF(SNAP_REMOTE_SERVER_TESTS)
    # Saving a segmentation opened from an sftp:// URL: plain Save uploads it
    # back, and Save As shows the URL. Run under the test server of the
    # RemoteSaveTest_* tests (ports 8979-8981). Like those, these GUI tests
    # are only added when asyncssh is installed.
    SET(_root "${CMAKE_CURRENT_BINARY_DIR}/Testing/RemoteSaveSFTP_Server")
    SET(_work "${CMAKE_CURRENT_BINARY_DIR}/Testing/RemoteSaveSFTP_Work")
    FILE(MAKE_DIRECTORY ${_work})
    SET(SNAP_GUI_TEST_LAUNCHER ${Python3_EXECUTABLE}
      ${SNAP_SOURCE_DIR}/Testing/RemoteServer/remote_test_server.py
      --root ${_root} --data ${TESTDATA_DIR}
      --sftp-port 8979 --http-port 8980 --fw-port 8981 --)
    ADD_SNAP_GUI_TEST(RemoteSaveSFTP
      -g "sftp://testuser@127.0.0.1:8979/MRIcrop-orig.gipl.gz"
      -s "sftp://testuser@127.0.0.1:8979/MRIcrop-seg.gipl.gz")
    SET_TESTS_PROPERTIES(RemoteSaveSFTP PROPERTIES
      WORKING_DIRECTORY ${_work}
      SKIP_RETURN_CODE 77)
    IF(WIN32)
      SET_PROPERTY(TEST RemoteSaveSFTP APPEND PROPERTY ENVIRONMENT "APPDATA=${_work}")
    ENDIF()

    # A new segmentation over a main image from an sftp:// URL: Save suggests a
    # file next to the main image on the server (ports 8982-8984)
    SET(_root "${CMAKE_CURRENT_BINARY_DIR}/Testing/RemoteSaveSFTPNewSeg_Server")
    SET(_work "${CMAKE_CURRENT_BINARY_DIR}/Testing/RemoteSaveSFTPNewSeg_Work")
    FILE(MAKE_DIRECTORY ${_work})
    SET(SNAP_GUI_TEST_LAUNCHER ${Python3_EXECUTABLE}
      ${SNAP_SOURCE_DIR}/Testing/RemoteServer/remote_test_server.py
      --root ${_root} --data ${TESTDATA_DIR}
      --sftp-port 8982 --http-port 8983 --fw-port 8984 --)
    ADD_SNAP_GUI_TEST(RemoteSaveSFTPNewSeg
      -g "sftp://testuser@127.0.0.1:8982/MRIcrop-orig.gipl.gz")
    SET_TESTS_PROPERTIES(RemoteSaveSFTPNewSeg PROPERTIES
      WORKING_DIRECTORY ${_work}
      SKIP_RETURN_CODE 77)
    IF(WIN32)
      SET_PROPERTY(TEST RemoteSaveSFTPNewSeg APPEND PROPERTY ENVIRONMENT "APPDATA=${_work}")
    ENDIF()

    # A workspace opened from an sftp:// URL: Save uploads it back, Save As
    # shows the URL, and the unsaved changes prompt uploads it (ports 8994-8996)
    SET(_root "${CMAKE_CURRENT_BINARY_DIR}/Testing/RemoteSaveWorkspaceSFTP_Server")
    SET(_work "${CMAKE_CURRENT_BINARY_DIR}/Testing/RemoteSaveWorkspaceSFTP_Work")
    FILE(MAKE_DIRECTORY ${_work})
    SET(SNAP_GUI_TEST_LAUNCHER ${Python3_EXECUTABLE}
      ${SNAP_SOURCE_DIR}/Testing/RemoteServer/remote_test_server.py
      --root ${_root} --data ${TESTDATA_DIR}
      --sftp-port 8994 --http-port 8995 --fw-port 8996 --)
    ADD_SNAP_GUI_TEST(RemoteSaveWorkspaceSFTP
      -w "sftp://testuser@127.0.0.1:8994/MRIcrop-with-mesh.itksnap")
    SET_TESTS_PROPERTIES(RemoteSaveWorkspaceSFTP PROPERTIES
      WORKING_DIRECTORY ${_work}
      SKIP_RETURN_CODE 77)
    IF(WIN32)
      SET_PROPERTY(TEST RemoteSaveWorkspaceSFTP APPEND PROPERTY ENVIRONMENT "APPDATA=${_work}")
    ENDIF()

    # A workspace in a Flywheel analysis made by a gear: the new segmentation
    # and the workspace are saved to the analysis's session (ports 9006-9008)
    SET(_root "${CMAKE_CURRENT_BINARY_DIR}/Testing/RemoteSaveFlywheelAnalysis_Server")
    SET(_work "${CMAKE_CURRENT_BINARY_DIR}/Testing/RemoteSaveFlywheelAnalysis_Work")
    FILE(MAKE_DIRECTORY ${_work})
    SET(SNAP_GUI_TEST_LAUNCHER ${Python3_EXECUTABLE}
      ${SNAP_SOURCE_DIR}/Testing/RemoteServer/remote_test_server.py
      --root ${_root} --data ${TESTDATA_DIR}
      --sftp-port 9006 --http-port 9007 --fw-port 9008 --)
    ADD_SNAP_GUI_TEST(RemoteSaveFlywheelAnalysis
      -w "fw://127.0.0.1:9008/analyses/n0001/files/MRIcrop-with-mesh.itksnap")
    SET_TESTS_PROPERTIES(RemoteSaveFlywheelAnalysis PROPERTIES
      WORKING_DIRECTORY ${_work}
      SKIP_RETURN_CODE 77)
    IF(WIN32)
      SET_PROPERTY(TEST RemoteSaveFlywheelAnalysis APPEND PROPERTY ENVIRONMENT "APPDATA=${_work}")
    ENDIF()
  ENDIF()

  # Saving a workspace opened from a URL from the unsaved changes dialog asks
  # for a local file (this used to crash)
  SET(SNAP_GUI_TEST_LAUNCHER ${Python3_EXECUTABLE}
    ${SNAP_SOURCE_DIR}/Testing/GUI/Qt/serve_slowly.py ${TESTDATA_DIR} 8922 0 --)
  ADD_SNAP_GUI_TEST(RemoteWorkspaceUnsaved
    -w "http://127.0.0.1:8922/MRIcrop-with-mesh.itksnap")
  UNSET(SNAP_GUI_TEST_LAUNCHER)
ENDIF()

# Workspace with two segmentations, the last of which is marked as active by
# itksnap-wt; the GUI test checks that it opens with that segmentation active
SET(WT_ACTIVE_SEG_WORKSPACE "${TEMP}/WorkspaceActiveSegmentation_wt.itksnap")
ADD_TEST(NAME WorkspaceToolSetActiveSeg
  COMMAND itksnap-wt
    -layers-set-main "${TESTDATA_DIR}/MRIcrop-orig.gipl.gz"
    -layers-add-seg "${TESTDATA_DIR}/MRIcrop-seg.gipl.gz"
    -layers-add-seg "${TESTDATA_DIR}/MRIcrop-seg-hippoR-04mm.nii.gz"
    -layers-pick 1 -props-set-active-seg
    -layers-pick 2 -props-set-active-seg
    -o "${WT_ACTIVE_SEG_WORKSPACE}")
SET_TESTS_PROPERTIES(WorkspaceToolSetActiveSeg PROPERTIES
  FIXTURES_SETUP WorkspaceActiveSegmentationData)

ADD_SNAP_GUI_TEST(WorkspaceActiveSegmentation -w "${WT_ACTIVE_SEG_WORKSPACE}")
SET_TESTS_PROPERTIES(WorkspaceActiveSegmentation PROPERTIES
  FIXTURES_REQUIRED WorkspaceActiveSegmentationData)

# Test: the DSS commands of itksnap-wt (temporary claims, job parameters, stages)
# with a real DSS server. It is only added when ITKSNAP_DSS_TEST_URL is set when
# CMake configures, because the CI counts skipped tests as failures. The server
# must run on this machine and without authentication, see the script
FIND_PACKAGE(Python3 COMPONENTS Interpreter QUIET)
IF(Python3_Interpreter_FOUND AND DEFINED ENV{ITKSNAP_DSS_TEST_URL})
  ADD_TEST(NAME WorkspaceToolDSS
    COMMAND ${Python3_EXECUTABLE}
      ${SNAP_SOURCE_DIR}/Testing/RemoteServer/dss_workspace_tool_test.py
      $<TARGET_FILE:itksnap-wt> ${TESTDATA_DIR} ${TEMP})
  SET_TESTS_PROPERTIES(WorkspaceToolDSS PROPERTIES
    SKIP_RETURN_CODE 77
    ENVIRONMENT "ITKSNAP_DSS_TEST_URL=$ENV{ITKSNAP_DSS_TEST_URL}")
ENDIF()

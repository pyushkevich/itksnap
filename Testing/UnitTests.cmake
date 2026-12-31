# Tests that do not run ITK-SNAP itself, and the programs they are built into. This
# file is included by Testing/SnapTesting.cmake, so paths are relative to the top of
# the source tree.
#
# The tests are built into a few programs, because each program takes a lot of disk
# space when the libraries are static (#353). The first argument of the program is the
# name of the test to run:
#
#   itksnap_logic_tests   tests that only need the logic library
#   itksnap_model_tests   tests that need the UI models
#   itksnap_qt_tests      tests that use Qt

# Build a program out of tests. Each file in TESTS has a function with the name of the
# file and the arguments of main(), e.g. int MyTest(int argc, char *argv[]) in
# MyTest.cxx. All other functions, classes and variables in the file must be in an
# anonymous namespace: many tests have classes with the same name, which the linker
# would mix up without any error. SOURCES are other files to compile into the program.
FUNCTION(SNAP_ADD_TEST_DRIVER SNAP_TEST_DRIVER)
  CMAKE_PARSE_ARGUMENTS(ARG "" "" "TESTS;SOURCES;LIBS" ${ARGN})
  SET(SNAP_TEST_DECLARATIONS)
  SET(SNAP_TEST_TABLE)
  FOREACH(_file ${ARG_TESTS})
    GET_FILENAME_COMPONENT(_test ${_file} NAME_WE)
    STRING(APPEND SNAP_TEST_DECLARATIONS "int ${_test}(int argc, char *argv[]);\n")
    STRING(APPEND SNAP_TEST_TABLE "  { \"${_test}\", ${_test} },\n")
  ENDFOREACH()
  SET(_main ${SNAP_BINARY_DIR}/Testing/${SNAP_TEST_DRIVER}.cxx)
  CONFIGURE_FILE(${SNAP_SOURCE_DIR}/Testing/TestDriver.cxx.in ${_main} @ONLY)

  # The manifest is the one of ITK-SNAP. NonAsciiPathTest needs it to get the UTF-8
  # process code page
  ADD_EXECUTABLE(${SNAP_TEST_DRIVER}
    ${_main} ${ARG_TESTS} ${ARG_SOURCES} ${SNAP_WIN32_MANIFEST})
  TARGET_LINK_LIBRARIES(${SNAP_TEST_DRIVER} ${ARG_LIBS})
  TARGET_INCLUDE_DIRECTORIES(${SNAP_TEST_DRIVER} PUBLIC ${SNAP_INCLUDE_DIRS})
ENDFUNCTION()

# This also checks that programs can be built using the logic library only, without
# Qt (which is in SNAP_EXTERNAL_LIBS but not in SNAP_EXTERNAL_LIBS_LITE). The
# itk*.cxx files are ITK's iterator tests, which iteratorTests.cxx calls
SNAP_ADD_TEST_DRIVER(itksnap_logic_tests
  TESTS
    Testing/Logic/FullExtentRegionTest.cxx
    Testing/Logic/ImageCoordinateGeometryTest.cxx
    Testing/Logic/IRISApplicationTest.cxx
    Testing/Logic/iteratorTests.cxx
    Testing/Logic/NonAsciiPathTest.cxx
    Testing/Logic/RemoteImageLoadTest.cxx
    Testing/Logic/SliceMaskTest.cxx
    Testing/Logic/SlicingPerformanceTest.cxx
    Testing/Logic/TestColorLabelTableFile.cxx
    Testing/Logic/TestDicomSeriesDetection.cxx
    Testing/Logic/TestExportWorkspace.cxx
    Testing/Logic/TestIRISSlicerPreview.cxx
    Testing/Logic/TestLarge2DSlicing.cxx
    Testing/Logic/TestLargeImageCheck.cxx
    Testing/Logic/TestMeshPipeline.cxx
    Testing/Logic/TestMovedWorkspace.cxx
    Testing/Logic/TestNrrdSequenceIO.cxx
    Testing/Logic/TestRebroadcaster.cxx
    Testing/Logic/TestRemoteFileCache.cxx
    Testing/Logic/TestRemoteURLs.cxx
    Testing/Logic/testRLE.cxx
    Testing/Logic/TestSegmentationLoadChecks.cxx
    Testing/Logic/TestSegmentationStatistics.cxx
    Testing/Logic/TestStripFilenameExtension.cxx
    Testing/Logic/TestTDigest.cxx
    Testing/Logic/TestTDigestSampling.cxx
    Testing/Logic/TestUndoPayloadAndObjectIds.cxx
    Testing/Logic/TestUndoRedo.cxx
    Testing/Logic/TestVTIImageIO.cxx
  SOURCES
    Testing/Logic/itkImageIteratorsForwardBackwardTest.cxx
    Testing/Logic/itkImageIteratorTest.cxx
    Testing/Logic/itkImageIteratorWithIndexTest.cxx
    Testing/Logic/itkImageRegionConstIteratorWithOnlyIndexTest.cxx
    Testing/Logic/itkImageRegionIteratorTest.cxx
    Testing/Logic/itkImageScanlineIteratorTest1.cxx
    Testing/Logic/itkIteratorTests.cxx
    Testing/Logic/itkRegionOfInterestImageFilterTest.cxx
  LIBS ${SNAP_EXTERNAL_LIBS_LITE} itksnaplogic)

SNAP_ADD_TEST_DRIVER(itksnap_model_tests
  TESTS
    Testing/GUI/Model/CursorHistoryTest.cxx
    Testing/GUI/Model/CursorRestoreTest.cxx
    Testing/GUI/Model/DLSObjectInteractionModelTest.cxx
    Testing/GUI/Model/DLSServerBackendTest.cxx
    Testing/GUI/Model/FreeRotation3DTest.cxx
    Testing/GUI/Model/FreeRotationOverlayTest.cxx
    Testing/GUI/Model/LabelPickingTest.cxx
    Testing/GUI/Model/PortReviewFixesTest.cxx
    Testing/GUI/Model/ReplayModesTest.cxx
    Testing/GUI/Model/ZoomShortcutsTest.cxx
  LIBS ${SNAP_EXTERNAL_LIBS} itksnapui_model itksnaplogic)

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

# Slicing of segmentations stored as RLE images
add_test(NAME BasicSlicingTestX39 COMMAND itkTestDriver
  --compare ${TESTDATA_DIR}/X39.nii.gz ${TEMP}/X39.nii.gz
  $<TARGET_FILE:itksnap_logic_tests> SlicingPerformanceTest
        ${TESTDATA_DIR}/MRIcrop-seg.gipl.gz
        ${TEMP}/X39.nii.gz
        X 39 irisRLE
)

add_test(NAME BasicSlicingTestY55 COMMAND itkTestDriver
  --compare ${TESTDATA_DIR}/Y55.nii.gz ${TEMP}/Y55.nii.gz
  $<TARGET_FILE:itksnap_logic_tests> SlicingPerformanceTest
        ${TESTDATA_DIR}/MRIcrop-seg.gipl.gz
        ${TEMP}/Y55.nii.gz
        Y 55 irisRLE
)

add_test(NAME BasicSlicingTestZ32 COMMAND itkTestDriver
  --compare ${TESTDATA_DIR}/Z32.nii.gz ${TEMP}/Z32.nii.gz
  $<TARGET_FILE:itksnap_logic_tests> SlicingPerformanceTest
        ${TESTDATA_DIR}/MRIcrop-seg.gipl.gz
        ${TEMP}/Z32.nii.gz
        Z 32 irisRLE
)

add_test(NAME SlicingPerformanceTestX300 COMMAND itkTestDriver
  --compare ${TESTDATA_DIR}/X300.mha ${TEMP}/X300.mha
  $<TARGET_FILE:itksnap_logic_tests> SlicingPerformanceTest
        ${TESTDATA_DIR}/vb-seg.mha
        ${TEMP}/X300.mha
        X 300 irisRLE
)

add_test(NAME SlicingPerformanceTestY300 COMMAND itkTestDriver
  --compare ${TESTDATA_DIR}/Y300.mha ${TEMP}/Y300.mha
  $<TARGET_FILE:itksnap_logic_tests> SlicingPerformanceTest
        ${TESTDATA_DIR}/vb-seg.mha
        ${TEMP}/Y300.mha
        Y 300 irisRLE
)

add_test(NAME SlicingPerformanceTestZ150 COMMAND itkTestDriver
  --compare ${TESTDATA_DIR}/Z150.mha ${TEMP}/Z150.mha
  $<TARGET_FILE:itksnap_logic_tests> SlicingPerformanceTest
        ${TESTDATA_DIR}/vb-seg.mha
        ${TEMP}/Z150.mha
        Z 150 irisRLE
)

add_test(NAME TDigestTest COMMAND itksnap_logic_tests TestTDigest ${TESTDATA_DIR}/tdigest_test.nii.gz 0.98)

# The exact image min and max when the t-digest samples the image (#332)
add_test(NAME TDigestSampling COMMAND itksnap_logic_tests TestTDigestSampling)

# RLE image (segmentation storage): slicing along every axis permutation and
# direction, and conversion to and from itk::Image, on a full-size and on a
# cropped segmentation
add_test(NAME RLEImageTest COMMAND itksnap_logic_tests testRLE ${TESTDATA_DIR}/MRIcrop-seg.gipl.gz)
add_test(NAME RLEImageTestCropped COMMAND itksnap_logic_tests testRLE ${TESTDATA_DIR}/MRIcrop-seg-hippoR-04mm.nii.gz)

# ITK's iterator tests, run on RLE images
add_test(NAME RLEIteratorTests COMMAND itksnap_logic_tests iteratorTests)

# Test: the full-extent region (cursor range, zoom to fit) in the reference space
add_test(NAME FullExtentRegion COMMAND itksnap_logic_tests FullExtentRegionTest ${TEMP})

# Test: the main logic object can be created without the GUI
add_test(NAME IRISApplicationTest COMMAND itksnap_logic_tests IRISApplicationTest)

# Test: folders and files with non-ASCII names
add_test(NAME NonAsciiPathTest COMMAND itksnap_logic_tests NonAsciiPathTest ${TEMP})

# Regression coverage for global anatomical-axis assignment of oblique images.
add_test(NAME ImageCoordinateGeometryTest
    COMMAND itksnap_logic_tests ImageCoordinateGeometryTest)

# Test: large-image size guard throws IRISException instead of crashing with SIGBUS
add_test(NAME TestLargeImageCheck COMMAND itksnap_logic_tests TestLargeImageCheck ${TEMP})

# Test: label description files with Windows line endings or no header are recognized
add_test(NAME TestColorLabelTableFile COMMAND itksnap_logic_tests TestColorLabelTableFile ${TEMP})

# Test: NRRD sequence (.seq.nrrd) export round-trips geometry and voxel values
add_test(NAME TestNrrdSequenceIO COMMAND itksnap_logic_tests TestNrrdSequenceIO ${TEMP})

# Test: choosing one series in a directory of DICOM series, incl. 4D CTA (#218)
add_test(NAME TestDicomSeriesDetection COMMAND itksnap_logic_tests TestDicomSeriesDetection ${TESTDATA_DIR})

# Test: the mask of obliquely sliced images, outside of which nothing is drawn (#193)
add_test(NAME SliceMaskTest COMMAND itksnap_logic_tests SliceMaskTest)

# Test: remote file cache stores, evicts and locks its metadata correctly
add_test(NAME TestRemoteFileCache COMMAND itksnap_logic_tests TestRemoteFileCache ${TEMP})

# Test: VTK XML image (.vti) IO handles orientation, extents and arrays
add_test(NAME TestVTIImageIO COMMAND itksnap_logic_tests TestVTIImageIO ${TEMP})

# Test: slicing from preview pipelines that only buffer the requested slice
add_test(NAME TestIRISSlicerPreview COMMAND itksnap_logic_tests TestIRISSlicerPreview)

# Test: rebroadcasting events between objects
add_test(NAME TestRebroadcaster COMMAND itksnap_logic_tests TestRebroadcaster)

# Test: checks when loading segmentations (overlap, single time point in 4D)
add_test(NAME TestSegmentationLoadChecks
  COMMAND itksnap_logic_tests TestSegmentationLoadChecks ${TESTDATA_DIR} ${TEMP})

# Test: layer nicknames from filenames with periods and compound extensions
add_test(NAME TestStripFilenameExtension COMMAND itksnap_logic_tests TestStripFilenameExtension)

# Test: the payload of undo points and the object ids of segmentations
add_test(NAME TestUndoPayloadAndObjectIds
  COMMAND itksnap_logic_tests TestUndoPayloadAndObjectIds ${TESTDATA_DIR} ${TEMP})

# Test: segmentation statistics with upsampled segmentations and rotated overlays
add_test(NAME TestSegmentationStatistics
  COMMAND itksnap_logic_tests TestSegmentationStatistics ${TESTDATA_DIR} ${TEMP})

# Parsing of remote URLs (no network access)
add_test(NAME TestRemoteURLs COMMAND itksnap_logic_tests TestRemoteURLs)

# Undo and redo of segmentation edits, per segmentation and per time point
add_test(NAME TestUndoRedo
  COMMAND itksnap_logic_tests TestUndoRedo ${TESTDATA_DIR} ${TEMP})

# Opening a workspace after it was copied or moved with its images
add_test(NAME TestMovedWorkspace
  COMMAND itksnap_logic_tests TestMovedWorkspace ${TESTDATA_DIR} ${TEMP})

# Exporting a workspace with copies of its images and meshes (#323)
add_test(NAME TestExportWorkspace
  COMMAND itksnap_logic_tests TestExportWorkspace ${TESTDATA_DIR} ${TEMP})

# Sampling of large 2D images (non-orthogonal slicing), with overlays and segmentations
add_test(NAME TestLarge2DSlicing
  COMMAND itksnap_logic_tests TestLarge2DSlicing ${TESTDATA_DIR} ${TEMP})

# The 3D meshes of a segmentation and of a level set, against marching cubes (#333)
add_test(NAME TestMeshPipeline
  COMMAND itksnap_logic_tests TestMeshPipeline ${TESTDATA_DIR} ${TEMP})

# Test: the UI language follows the user's preferred languages, not the region (#210)
add_test(NAME TestTranslationLocale COMMAND itksnap_qt_tests TestTranslationLocale)

# Test: the 3D view follows image free rotation (#229)
add_test(NAME FreeRotation3D COMMAND itksnap_model_tests FreeRotation3DTest ${TEMP})

# Test: image free rotation rotates the overlays with the main image (#228)
add_test(NAME FreeRotationOverlay COMMAND itksnap_model_tests FreeRotationOverlayTest ${TEMP})

# Test: zooming in and out with the keyboard, and panning (#324)
add_test(NAME ZoomShortcuts COMMAND itksnap_model_tests ZoomShortcutsTest ${TESTDATA_DIR} ${TEMP})

# Test: the AI brush's objects, with a fake deep learning server (#217)
add_test(NAME DLSObjectInteraction COMMAND itksnap_model_tests DLSObjectInteractionModelTest ${TESTDATA_DIR} ${TEMP})

# Test: the AI brush's objects with a real deep learning server (#217). It is
# only added when ITKSNAP_DLS_TEST_URL=host:port is set when CMake configures,
# because the CI counts skipped tests as failures. The test is always compiled
if(DEFINED ENV{ITKSNAP_DLS_TEST_URL})
  add_test(NAME DLSServerBackend COMMAND itksnap_model_tests DLSServerBackendTest ${TESTDATA_DIR} ${TEMP})
  set_tests_properties(DLSServerBackend PROPERTIES
    SKIP_RETURN_CODE 77
    ENVIRONMENT "ITKSNAP_DLS_TEST_URL=$ENV{ITKSNAP_DLS_TEST_URL}")
endif()

# Test: picking the active and paint over labels by clicking on a voxel (#208)
add_test(NAME LabelPicking COMMAND itksnap_model_tests LabelPickingTest ${TESTDATA_DIR} ${TEMP})

# Test: bugs found by the FlyWheel web port of ITK-SNAP (#336)
add_test(NAME PortReviewFixes COMMAND itksnap_model_tests PortReviewFixesTest ${TESTDATA_DIR} ${TEMP})

# Test: images and workspaces reopen at the saved cursor and time point (#157)
add_test(NAME CursorRestore COMMAND itksnap_model_tests CursorRestoreTest ${TESTDATA_DIR} ${TEMP})

# Test: the history of cursor places for Back, Forward and Reset (#157)
add_test(NAME CursorHistory COMMAND itksnap_model_tests CursorHistoryTest ${TESTDATA_DIR} ${TEMP})

# Test: 4D replay is only allowed in the crosshairs and zoom/pan modes (#217)
add_test(NAME ReplayModes COMMAND itksnap_model_tests ReplayModesTest ${TESTDATA_DIR} ${TEMP})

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

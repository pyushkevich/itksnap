# Tests that are programs of their own: they need no network and do not run
# ITK-SNAP itself. This file is included by Testing/SnapTesting.cmake, so paths
# are relative to the top of the source tree.

ADD_EXECUTABLE(SlicingPerformanceTest Testing/Logic/SlicingPerformanceTest.cxx)
TARGET_LINK_LIBRARIES(SlicingPerformanceTest ${ITK_LIBRARIES})
TARGET_INCLUDE_DIRECTORIES(SlicingPerformanceTest PUBLIC ${SNAP_INCLUDE_DIRS})

ADD_EXECUTABLE(testRLE Testing/Logic/testRLE.cxx)
TARGET_LINK_LIBRARIES(testRLE ${ITK_LIBRARIES})
TARGET_INCLUDE_DIRECTORIES(testRLE PUBLIC ${SNAP_INCLUDE_DIRS})

ADD_EXECUTABLE(testTDigest Testing/Logic/TestTDigest.cxx)
TARGET_LINK_LIBRARIES(testTDigest ${ITK_LIBRARIES})
TARGET_INCLUDE_DIRECTORIES(testTDigest PUBLIC ${SNAP_INCLUDE_DIRS})

ADD_EXECUTABLE(testTDigestSampling Testing/Logic/TestTDigestSampling.cxx)
TARGET_LINK_LIBRARIES(testTDigestSampling ${ITK_LIBRARIES})
TARGET_INCLUDE_DIRECTORIES(testTDigestSampling PUBLIC ${SNAP_INCLUDE_DIRS})

ADD_EXECUTABLE(iteratorTests
    Testing/Logic/itkRegionOfInterestImageFilterTest.cxx
    Testing/Logic/itkIteratorTests.cxx
    Testing/Logic/itkImageIteratorsForwardBackwardTest.cxx
    Testing/Logic/itkImageIteratorTest.cxx
    Testing/Logic/itkImageIteratorWithIndexTest.cxx
    Testing/Logic/itkImageRegionConstIteratorWithOnlyIndexTest.cxx
    Testing/Logic/itkImageRegionIteratorTest.cxx
    Testing/Logic/itkImageScanlineIteratorTest1.cxx
    Testing/Logic/iteratorTests.cxx)
TARGET_LINK_LIBRARIES(iteratorTests ${ITK_LIBRARIES})
TARGET_INCLUDE_DIRECTORIES(iteratorTests PUBLIC ${SNAP_INCLUDE_DIRS})

add_test(NAME BasicSlicingTestX39 COMMAND itkTestDriver
  --compare ${TESTDATA_DIR}/X39.nii.gz ${TEMP}/X39.nii.gz
  $<TARGET_FILE:SlicingPerformanceTest>
        ${TESTDATA_DIR}/MRIcrop-seg.gipl.gz
        ${TEMP}/X39.nii.gz
        X 39 irisRLE
)

add_test(NAME BasicSlicingTestY55 COMMAND itkTestDriver
  --compare ${TESTDATA_DIR}/Y55.nii.gz ${TEMP}/Y55.nii.gz
  $<TARGET_FILE:SlicingPerformanceTest>
        ${TESTDATA_DIR}/MRIcrop-seg.gipl.gz
        ${TEMP}/Y55.nii.gz
        Y 55 irisRLE
)

add_test(NAME BasicSlicingTestZ32 COMMAND itkTestDriver
  --compare ${TESTDATA_DIR}/Z32.nii.gz ${TEMP}/Z32.nii.gz
  $<TARGET_FILE:SlicingPerformanceTest>
        ${TESTDATA_DIR}/MRIcrop-seg.gipl.gz
        ${TEMP}/Z32.nii.gz
        Z 32 irisRLE
)

add_test(NAME SlicingPerformanceTestX300 COMMAND itkTestDriver
  --compare ${TESTDATA_DIR}/X300.mha ${TEMP}/X300.mha
  $<TARGET_FILE:SlicingPerformanceTest>
        ${TESTDATA_DIR}/vb-seg.mha
        ${TEMP}/X300.mha
        X 300 irisRLE
)

add_test(NAME SlicingPerformanceTestY300 COMMAND itkTestDriver
  --compare ${TESTDATA_DIR}/Y300.mha ${TEMP}/Y300.mha
  $<TARGET_FILE:SlicingPerformanceTest>
        ${TESTDATA_DIR}/vb-seg.mha
        ${TEMP}/Y300.mha
        Y 300 irisRLE
)

add_test(NAME SlicingPerformanceTestZ150 COMMAND itkTestDriver
  --compare ${TESTDATA_DIR}/Z150.mha ${TEMP}/Z150.mha
  $<TARGET_FILE:SlicingPerformanceTest>
        ${TESTDATA_DIR}/vb-seg.mha
        ${TEMP}/Z150.mha
        Z 150 irisRLE
)

add_test(NAME TDigestTest COMMAND testTDigest ${TESTDATA_DIR}/tdigest_test.nii.gz 0.98)

# The exact image min and max when the t-digest samples the image (#332)
add_test(NAME TDigestSampling COMMAND testTDigestSampling)

# RLE image (segmentation storage): slicing along every axis permutation and
# direction, and conversion to and from itk::Image, on a full-size and on a
# cropped segmentation
add_test(NAME RLEImageTest COMMAND testRLE ${TESTDATA_DIR}/MRIcrop-seg.gipl.gz)
add_test(NAME RLEImageTestCropped COMMAND testRLE ${TESTDATA_DIR}/MRIcrop-seg-hippoR-04mm.nii.gz)

# ITK's iterator tests, run on RLE images
add_test(NAME RLEIteratorTests COMMAND iteratorTests)

# Test: the full-extent region (cursor range, zoom to fit) in the reference space
ADD_EXECUTABLE(FullExtentRegionTest
    Testing/Logic/FullExtentRegionTest.cxx)
TARGET_LINK_LIBRARIES(FullExtentRegionTest ${SNAP_EXTERNAL_LIBS} itksnaplogic)
TARGET_INCLUDE_DIRECTORIES(FullExtentRegionTest PUBLIC ${SNAP_INCLUDE_DIRS})

add_test(NAME FullExtentRegion COMMAND FullExtentRegionTest ${TEMP})

# This test basically checks whether we can build using the logic library onlu
ADD_EXECUTABLE(logic_api_test
    Testing/Logic/IRISApplicationTest.cxx)
TARGET_LINK_LIBRARIES(logic_api_test ${SNAP_EXTERNAL_LIBS} itksnaplogic)
TARGET_INCLUDE_DIRECTORIES(logic_api_test PUBLIC ${SNAP_INCLUDE_DIRS})

add_test(NAME IRISApplicationTest COMMAND logic_api_test)

# Needs the same manifest as the main executable to get the UTF-8 process code page
ADD_EXECUTABLE(nonascii_path_test
    Testing/Logic/NonAsciiPathTest.cxx ${SNAP_WIN32_MANIFEST})
TARGET_LINK_LIBRARIES(nonascii_path_test ${SNAP_EXTERNAL_LIBS} itksnaplogic)
TARGET_INCLUDE_DIRECTORIES(nonascii_path_test PUBLIC ${SNAP_INCLUDE_DIRS})

add_test(NAME NonAsciiPathTest COMMAND nonascii_path_test ${TEMP})

# Regression coverage for global anatomical-axis assignment of oblique images.
ADD_EXECUTABLE(image_coordinate_geometry_test
    Testing/Logic/ImageCoordinateGeometryTest.cxx)
TARGET_LINK_LIBRARIES(image_coordinate_geometry_test
    ${SNAP_EXTERNAL_LIBS} itksnaplogic)
TARGET_INCLUDE_DIRECTORIES(image_coordinate_geometry_test PUBLIC
    ${SNAP_INCLUDE_DIRS})

add_test(NAME ImageCoordinateGeometryTest
    COMMAND image_coordinate_geometry_test)

# Test: large-image size guard throws IRISException instead of crashing with SIGBUS
ADD_EXECUTABLE(TestLargeImageCheck
    Testing/Logic/TestLargeImageCheck.cxx)
TARGET_LINK_LIBRARIES(TestLargeImageCheck ${SNAP_EXTERNAL_LIBS} itksnaplogic)
TARGET_INCLUDE_DIRECTORIES(TestLargeImageCheck PUBLIC ${SNAP_INCLUDE_DIRS})

add_test(NAME TestLargeImageCheck COMMAND TestLargeImageCheck ${TEMP})

# Test: label description files with Windows line endings or no header are recognized
ADD_EXECUTABLE(TestColorLabelTableFile
    Testing/Logic/TestColorLabelTableFile.cxx)
TARGET_LINK_LIBRARIES(TestColorLabelTableFile ${SNAP_EXTERNAL_LIBS} itksnaplogic)
TARGET_INCLUDE_DIRECTORIES(TestColorLabelTableFile PUBLIC ${SNAP_INCLUDE_DIRS})

add_test(NAME TestColorLabelTableFile COMMAND TestColorLabelTableFile ${TEMP})

# Test: NRRD sequence (.seq.nrrd) export round-trips geometry and voxel values
ADD_EXECUTABLE(TestNrrdSequenceIO
    Testing/Logic/TestNrrdSequenceIO.cxx)
TARGET_LINK_LIBRARIES(TestNrrdSequenceIO ${SNAP_EXTERNAL_LIBS} itksnaplogic)
TARGET_INCLUDE_DIRECTORIES(TestNrrdSequenceIO PUBLIC ${SNAP_INCLUDE_DIRS})

add_test(NAME TestNrrdSequenceIO COMMAND TestNrrdSequenceIO ${TEMP})

# Test: choosing one series in a directory of DICOM series, incl. 4D CTA (#218)
ADD_EXECUTABLE(TestDicomSeriesDetection
    Testing/Logic/TestDicomSeriesDetection.cxx)
TARGET_LINK_LIBRARIES(TestDicomSeriesDetection ${SNAP_EXTERNAL_LIBS} itksnaplogic)
TARGET_INCLUDE_DIRECTORIES(TestDicomSeriesDetection PUBLIC ${SNAP_INCLUDE_DIRS})

add_test(NAME TestDicomSeriesDetection COMMAND TestDicomSeriesDetection ${TESTDATA_DIR})

# Test: the mask of obliquely sliced images, outside of which nothing is drawn (#193)
ADD_EXECUTABLE(SliceMaskTest
    Testing/Logic/SliceMaskTest.cxx)
TARGET_LINK_LIBRARIES(SliceMaskTest ${SNAP_EXTERNAL_LIBS} itksnaplogic)
TARGET_INCLUDE_DIRECTORIES(SliceMaskTest PUBLIC ${SNAP_INCLUDE_DIRS})

add_test(NAME SliceMaskTest COMMAND SliceMaskTest)

# Test: remote file cache stores, evicts and locks its metadata correctly
ADD_EXECUTABLE(TestRemoteFileCache
    Testing/Logic/TestRemoteFileCache.cxx)
TARGET_LINK_LIBRARIES(TestRemoteFileCache ${SNAP_EXTERNAL_LIBS} itksnaplogic)
TARGET_INCLUDE_DIRECTORIES(TestRemoteFileCache PUBLIC ${SNAP_INCLUDE_DIRS})

add_test(NAME TestRemoteFileCache COMMAND TestRemoteFileCache ${TEMP})

# Test: VTK XML image (.vti) IO handles orientation, extents and arrays
ADD_EXECUTABLE(TestVTIImageIO
    Testing/Logic/TestVTIImageIO.cxx)
TARGET_LINK_LIBRARIES(TestVTIImageIO ${SNAP_EXTERNAL_LIBS} itksnaplogic)
TARGET_INCLUDE_DIRECTORIES(TestVTIImageIO PUBLIC ${SNAP_INCLUDE_DIRS})

add_test(NAME TestVTIImageIO COMMAND TestVTIImageIO ${TEMP})

# Test: slicing from preview pipelines that only buffer the requested slice
ADD_EXECUTABLE(TestIRISSlicerPreview
    Testing/Logic/TestIRISSlicerPreview.cxx)
TARGET_LINK_LIBRARIES(TestIRISSlicerPreview ${SNAP_EXTERNAL_LIBS} itksnaplogic)
TARGET_INCLUDE_DIRECTORIES(TestIRISSlicerPreview PUBLIC ${SNAP_INCLUDE_DIRS})

add_test(NAME TestIRISSlicerPreview COMMAND TestIRISSlicerPreview)

# Test: rebroadcasting events between objects
ADD_EXECUTABLE(TestRebroadcaster
    Testing/Logic/TestRebroadcaster.cxx)
TARGET_LINK_LIBRARIES(TestRebroadcaster ${SNAP_EXTERNAL_LIBS} itksnaplogic)
TARGET_INCLUDE_DIRECTORIES(TestRebroadcaster PUBLIC ${SNAP_INCLUDE_DIRS})

add_test(NAME TestRebroadcaster COMMAND TestRebroadcaster)

# Test: checks when loading segmentations (overlap, single time point in 4D)
ADD_EXECUTABLE(TestSegmentationLoadChecks
    Testing/Logic/TestSegmentationLoadChecks.cxx)
TARGET_LINK_LIBRARIES(TestSegmentationLoadChecks ${SNAP_EXTERNAL_LIBS} itksnaplogic)
TARGET_INCLUDE_DIRECTORIES(TestSegmentationLoadChecks PUBLIC ${SNAP_INCLUDE_DIRS})

add_test(NAME TestSegmentationLoadChecks
  COMMAND TestSegmentationLoadChecks ${TESTDATA_DIR} ${TEMP})

# Test: layer nicknames from filenames with periods and compound extensions
ADD_EXECUTABLE(TestStripFilenameExtension
    Testing/Logic/TestStripFilenameExtension.cxx)
TARGET_LINK_LIBRARIES(TestStripFilenameExtension ${SNAP_EXTERNAL_LIBS} itksnaplogic)
TARGET_INCLUDE_DIRECTORIES(TestStripFilenameExtension PUBLIC ${SNAP_INCLUDE_DIRS})

add_test(NAME TestStripFilenameExtension COMMAND TestStripFilenameExtension)

# Test: segmentation statistics with upsampled segmentations and rotated overlays
ADD_EXECUTABLE(TestUndoPayloadAndObjectIds
    Testing/Logic/TestUndoPayloadAndObjectIds.cxx)
TARGET_LINK_LIBRARIES(TestUndoPayloadAndObjectIds ${SNAP_EXTERNAL_LIBS} itksnaplogic)
TARGET_INCLUDE_DIRECTORIES(TestUndoPayloadAndObjectIds PUBLIC ${SNAP_INCLUDE_DIRS})

add_test(NAME TestUndoPayloadAndObjectIds
  COMMAND TestUndoPayloadAndObjectIds ${TESTDATA_DIR} ${TEMP})

ADD_EXECUTABLE(TestSegmentationStatistics
    Testing/Logic/TestSegmentationStatistics.cxx)
TARGET_LINK_LIBRARIES(TestSegmentationStatistics ${SNAP_EXTERNAL_LIBS} itksnaplogic)
TARGET_INCLUDE_DIRECTORIES(TestSegmentationStatistics PUBLIC ${SNAP_INCLUDE_DIRS})

add_test(NAME TestSegmentationStatistics
  COMMAND TestSegmentationStatistics ${TESTDATA_DIR} ${TEMP})

# Parsing of remote URLs (no network access)
ADD_EXECUTABLE(TestRemoteURLs
    Testing/Logic/TestRemoteURLs.cxx)
TARGET_LINK_LIBRARIES(TestRemoteURLs ${SNAP_EXTERNAL_LIBS} itksnaplogic)
TARGET_INCLUDE_DIRECTORIES(TestRemoteURLs PUBLIC ${SNAP_INCLUDE_DIRS})

add_test(NAME TestRemoteURLs COMMAND TestRemoteURLs)

# Undo and redo of segmentation edits, per segmentation and per time point
ADD_EXECUTABLE(TestUndoRedo
    Testing/Logic/TestUndoRedo.cxx)
TARGET_LINK_LIBRARIES(TestUndoRedo ${SNAP_EXTERNAL_LIBS} itksnaplogic)
TARGET_INCLUDE_DIRECTORIES(TestUndoRedo PUBLIC ${SNAP_INCLUDE_DIRS})

add_test(NAME TestUndoRedo
  COMMAND TestUndoRedo ${TESTDATA_DIR} ${TEMP})

# Opening a workspace after it was copied or moved with its images
ADD_EXECUTABLE(TestMovedWorkspace
    Testing/Logic/TestMovedWorkspace.cxx)
TARGET_LINK_LIBRARIES(TestMovedWorkspace ${SNAP_EXTERNAL_LIBS} itksnaplogic)
TARGET_INCLUDE_DIRECTORIES(TestMovedWorkspace PUBLIC ${SNAP_INCLUDE_DIRS})

add_test(NAME TestMovedWorkspace
  COMMAND TestMovedWorkspace ${TESTDATA_DIR} ${TEMP})

# Exporting a workspace with copies of its images and meshes (#323)
ADD_EXECUTABLE(TestExportWorkspace
    Testing/Logic/TestExportWorkspace.cxx)
TARGET_LINK_LIBRARIES(TestExportWorkspace ${SNAP_EXTERNAL_LIBS} itksnaplogic)
TARGET_INCLUDE_DIRECTORIES(TestExportWorkspace PUBLIC ${SNAP_INCLUDE_DIRS})

add_test(NAME TestExportWorkspace
  COMMAND TestExportWorkspace ${TESTDATA_DIR} ${TEMP})

# Sampling of large 2D images (non-orthogonal slicing), with overlays and segmentations
ADD_EXECUTABLE(TestLarge2DSlicing
    Testing/Logic/TestLarge2DSlicing.cxx)
TARGET_LINK_LIBRARIES(TestLarge2DSlicing ${SNAP_EXTERNAL_LIBS} itksnaplogic)
TARGET_INCLUDE_DIRECTORIES(TestLarge2DSlicing PUBLIC ${SNAP_INCLUDE_DIRS})

add_test(NAME TestLarge2DSlicing
  COMMAND TestLarge2DSlicing ${TESTDATA_DIR} ${TEMP})

# The 3D meshes of a segmentation and of a level set, against marching cubes (#333)
ADD_EXECUTABLE(TestMeshPipeline
    Testing/Logic/TestMeshPipeline.cxx)
TARGET_LINK_LIBRARIES(TestMeshPipeline ${SNAP_EXTERNAL_LIBS} itksnaplogic)
TARGET_INCLUDE_DIRECTORIES(TestMeshPipeline PUBLIC ${SNAP_INCLUDE_DIRS})

add_test(NAME TestMeshPipeline
  COMMAND TestMeshPipeline ${TESTDATA_DIR} ${TEMP})

# Test: the UI language follows the user's preferred languages, not the region (#210)
ADD_EXECUTABLE(TestTranslationLocale
    Testing/GUI/Qt/TestTranslationLocale.cxx
    GUI/Qt/Components/QtTranslationLocale.cxx)
TARGET_LINK_LIBRARIES(TestTranslationLocale Qt6::Core)
IF(APPLE)
  TARGET_LINK_LIBRARIES(TestTranslationLocale "-framework CoreFoundation")
ENDIF(APPLE)
TARGET_INCLUDE_DIRECTORIES(TestTranslationLocale PUBLIC ${SNAP_SOURCE_DIR}/GUI/Qt/Components)

add_test(NAME TestTranslationLocale COMMAND TestTranslationLocale)

# Test: the 3D view follows image free rotation (#229)
ADD_EXECUTABLE(FreeRotation3DTest
    Testing/GUI/Model/FreeRotation3DTest.cxx)
TARGET_LINK_LIBRARIES(FreeRotation3DTest ${SNAP_EXTERNAL_LIBS} itksnapui_model itksnaplogic)
TARGET_INCLUDE_DIRECTORIES(FreeRotation3DTest PUBLIC ${SNAP_INCLUDE_DIRS})

add_test(NAME FreeRotation3D COMMAND FreeRotation3DTest ${TEMP})

# Test: image free rotation rotates the overlays with the main image (#228)
ADD_EXECUTABLE(FreeRotationOverlayTest
    Testing/GUI/Model/FreeRotationOverlayTest.cxx)
TARGET_LINK_LIBRARIES(FreeRotationOverlayTest ${SNAP_EXTERNAL_LIBS} itksnapui_model itksnaplogic)
TARGET_INCLUDE_DIRECTORIES(FreeRotationOverlayTest PUBLIC ${SNAP_INCLUDE_DIRS})

add_test(NAME FreeRotationOverlay COMMAND FreeRotationOverlayTest ${TEMP})

# Test: zooming in and out with the keyboard, and panning (#324)
ADD_EXECUTABLE(ZoomShortcutsTest
    Testing/GUI/Model/ZoomShortcutsTest.cxx)
TARGET_LINK_LIBRARIES(ZoomShortcutsTest ${SNAP_EXTERNAL_LIBS} itksnapui_model itksnaplogic)
TARGET_INCLUDE_DIRECTORIES(ZoomShortcutsTest PUBLIC ${SNAP_INCLUDE_DIRS})

add_test(NAME ZoomShortcuts COMMAND ZoomShortcutsTest ${TESTDATA_DIR} ${TEMP})

# Test: the AI brush's objects, with a fake deep learning server (#217)
ADD_EXECUTABLE(DLSObjectInteractionModelTest
    Testing/GUI/Model/DLSObjectInteractionModelTest.cxx)
TARGET_LINK_LIBRARIES(DLSObjectInteractionModelTest ${SNAP_EXTERNAL_LIBS} itksnapui_model itksnaplogic)
TARGET_INCLUDE_DIRECTORIES(DLSObjectInteractionModelTest PUBLIC ${SNAP_INCLUDE_DIRS})

add_test(NAME DLSObjectInteraction COMMAND DLSObjectInteractionModelTest ${TESTDATA_DIR} ${TEMP})

# Test: the AI brush's objects with a real deep learning server (#217). It is
# only added when ITKSNAP_DLS_TEST_URL=host:port is set when CMake configures,
# because the CI counts skipped tests as failures. The executable is always built
ADD_EXECUTABLE(DLSServerBackendTest
    Testing/GUI/Model/DLSServerBackendTest.cxx)
TARGET_LINK_LIBRARIES(DLSServerBackendTest ${SNAP_EXTERNAL_LIBS} itksnapui_model itksnaplogic)
TARGET_INCLUDE_DIRECTORIES(DLSServerBackendTest PUBLIC ${SNAP_INCLUDE_DIRS})

if(DEFINED ENV{ITKSNAP_DLS_TEST_URL})
  add_test(NAME DLSServerBackend COMMAND DLSServerBackendTest ${TESTDATA_DIR} ${TEMP})
  set_tests_properties(DLSServerBackend PROPERTIES
    SKIP_RETURN_CODE 77
    ENVIRONMENT "ITKSNAP_DLS_TEST_URL=$ENV{ITKSNAP_DLS_TEST_URL}")
endif()

# Test: picking the active and paint over labels by clicking on a voxel (#208)
ADD_EXECUTABLE(LabelPickingTest
    Testing/GUI/Model/LabelPickingTest.cxx)
TARGET_LINK_LIBRARIES(LabelPickingTest ${SNAP_EXTERNAL_LIBS} itksnapui_model itksnaplogic)
TARGET_INCLUDE_DIRECTORIES(LabelPickingTest PUBLIC ${SNAP_INCLUDE_DIRS})

add_test(NAME LabelPicking COMMAND LabelPickingTest ${TESTDATA_DIR} ${TEMP})

# Test: bugs found by the FlyWheel web port of ITK-SNAP (#336)
ADD_EXECUTABLE(PortReviewFixesTest
    Testing/GUI/Model/PortReviewFixesTest.cxx)
TARGET_LINK_LIBRARIES(PortReviewFixesTest ${SNAP_EXTERNAL_LIBS} itksnapui_model itksnaplogic)
TARGET_INCLUDE_DIRECTORIES(PortReviewFixesTest PUBLIC ${SNAP_INCLUDE_DIRS})

add_test(NAME PortReviewFixes COMMAND PortReviewFixesTest ${TESTDATA_DIR} ${TEMP})

# Test: images and workspaces reopen at the saved cursor and time point (#157)
ADD_EXECUTABLE(CursorRestoreTest
    Testing/GUI/Model/CursorRestoreTest.cxx)
TARGET_LINK_LIBRARIES(CursorRestoreTest ${SNAP_EXTERNAL_LIBS} itksnapui_model itksnaplogic)
TARGET_INCLUDE_DIRECTORIES(CursorRestoreTest PUBLIC ${SNAP_INCLUDE_DIRS})

add_test(NAME CursorRestore COMMAND CursorRestoreTest ${TESTDATA_DIR} ${TEMP})

# Test: the history of cursor places for Back, Forward and Reset (#157)
ADD_EXECUTABLE(CursorHistoryTest
    Testing/GUI/Model/CursorHistoryTest.cxx)
TARGET_LINK_LIBRARIES(CursorHistoryTest ${SNAP_EXTERNAL_LIBS} itksnapui_model itksnaplogic)
TARGET_INCLUDE_DIRECTORIES(CursorHistoryTest PUBLIC ${SNAP_INCLUDE_DIRS})

add_test(NAME CursorHistory COMMAND CursorHistoryTest ${TESTDATA_DIR} ${TEMP})

# Test: 4D replay is only allowed in the crosshairs and zoom/pan modes (#217)
ADD_EXECUTABLE(ReplayModesTest
    Testing/GUI/Model/ReplayModesTest.cxx)
TARGET_LINK_LIBRARIES(ReplayModesTest ${SNAP_EXTERNAL_LIBS} itksnapui_model itksnaplogic)
TARGET_INCLUDE_DIRECTORIES(ReplayModesTest PUBLIC ${SNAP_INCLUDE_DIRS})

add_test(NAME ReplayModes COMMAND ReplayModesTest ${TESTDATA_DIR} ${TEMP})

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

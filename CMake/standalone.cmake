#############################################
# REQUIRE ITK 5.4 OR LATER                 #
#############################################
FIND_PACKAGE(ITK 5.4 REQUIRED COMPONENTS
  ITKAnisotropicSmoothing
  ITKAntiAlias
  ITKBiasCorrection
  ITKBinaryMathematicalMorphology
  ITKColormap
  ITKCommon
  ITKConnectedComponents
  ITKConvolution
  ITKDisplacementField
  ITKDistanceMap
  ITKFFT
  ITKFiniteDifference
  ITKGDCM
  ITKIOGDCM
  ITKIOGE
  ITKIOGIPL
  ITKIOImageBase
  ITKIOMeshBase
  ITKIOMeta
  ITKIONIFTI
  ITKIONRRD
  ITKIORAW
  ITKIOSiemens
  ITKIOTransformBase
  ITKIOVTK
  ITKIOXML
  ITKImageAdaptors
  ITKImageCompare
  ITKImageCompose
  ITKImageFeature
  ITKImageFilterBase
  ITKImageFunction
  ITKImageGradient
  ITKImageGrid
  ITKImageIntensity
  ITKImageLabel
  ITKImageNoise
  ITKImageStatistics
  ITKLabelMap
  ITKLabelVoting
  ITKLevelSets
  ITKMathematicalMorphology
  ITKMesh
  ITKRegistrationCommon
  ITKSmoothing
  ITKSpatialObjects
  ITKStatistics
  ITKTestKernel
  ITKThresholding
  ITKTransform
  ITKTransformFactory
  ITKVTK
  ITKWatersheds
  ITKZLIB
  ITKImageIO
  ITKMeshIO
  ITKNIFTI
  ITKTransformIO
  MorphologicalContourInterpolation)

INCLUDE(${ITK_USE_FILE})

#############################################
# REQUIRE VTK                               #
#############################################
IF(SNAP_BUILD_QT_GUI)
  SET(SNAP_VTK_QT_COMPONENTS GUISupportQt RenderingExternal)
ENDIF()

FIND_PACKAGE(VTK 9.3.1 REQUIRED COMPONENTS
  ${SNAP_VTK_QT_COMPONENTS}
  ChartsCore
  CommonComputationalGeometry
  CommonCore
  CommonDataModel
  CommonExecutionModel
  CommonMath
  CommonTransforms
  FiltersCore
  FiltersGeneral
  FiltersGeometry
  FiltersSources
  IOExport
  IOGeometry
  IOImage
  IOLegacy
  IOPLY
  ImagingCore
  ImagingGeneral
  InteractionStyle
  InteractionWidgets
  RenderingAnnotation
  RenderingContext2D
  RenderingContextOpenGL2
  RenderingCore
  RenderingLOD
  RenderingOpenGL2
  RenderingUI
  RenderingVolume
  RenderingVolumeOpenGL2
  RenderingGL2PSOpenGL2
  ViewsContext2D)

#############################################
# REQUIRE QT6                               #
#############################################
IF(SNAP_BUILD_QT_GUI)

  FIND_PACKAGE(Qt6Widgets 6.9.3 REQUIRED)
  FIND_PACKAGE(Qt6OpenGL 6.9.3 REQUIRED)
  FIND_PACKAGE(Qt6Concurrent 6.9.3 REQUIRED)
  FIND_PACKAGE(Qt6Qml 6.9.3 REQUIRED)
  FIND_PACKAGE(Qt6LinguistTools 6.9.3 REQUIRED)

  SET(SNAP_QT_INCLUDE_DIRS
    ${Qt6Widgets_INCLUDE_DIRS}
    ${Qt6OpenGL_INCLUDE_DIRS}
    ${Qt6Concurrent_INCLUDE_DIRS}
    ${Qt6Qml_INCLUDE_DIRS}
    ${Qt6LinguistTools_INCLUDE_DIRS}
  )

  SET(SNAP_QT_LIBRARIES
    Qt6::Widgets
    Qt6::OpenGL
    Qt6::Concurrent
    Qt6::Qml
  )

  # On Linux the X11Extras library is required
  # IF(UNIX AND NOT APPLE)
  #   FIND_PACKAGE(Qt6X11Extras)
  #   SET(SNAP_QT_INCLUDE_DIRS ${SNAP_QT_INCLUDE_DIRS} ${Qt6X11Extras_INCLUDE_DIRS})
  #   SET(SNAP_QT_LIBRARIES ${SNAP_QT_LIBRARIES} Qt6::X11Extras)
  # ENDIF()

  # Set vars for the QT binary and library directories
  GET_FILENAME_COMPONENT(QT_BINARY_DIR "${Qt6Core_DIR}/../../../bin" ABSOLUTE)
  GET_FILENAME_COMPONENT(QT_LIBRARY_DIR "${Qt6Core_DIR}/../../" ABSOLUTE)

  # Set the QTVERSION var
  SET(QTVERSION ${Qt6Widgets_VERSION})

ELSE()

  SET(QTVERSION "none")

ENDIF()

# Look for CURL
IF(SNAP_WITH_REMOTE_IO)
  FIND_PACKAGE(CURL)
  IF(CURL_FOUND)
    INCLUDE_DIRECTORIES(${CURL_INCLUDE_DIR})
  ENDIF(CURL_FOUND)
ENDIF()

# Look for LIBSSH
IF(SNAP_WITH_SSH)
  FIND_PACKAGE(LIBSSH REQUIRED)
  IF(LIBSSH_FOUND)
    IF(LIBSSH_INCLUDE_DIR)
      MESSAGE(STATUS "LIBSSH include dir: ${LIBSSH_INCLUDE_DIR}")
      INCLUDE_DIRECTORIES(${LIBSSH_INCLUDE_DIR})
    ELSE()
      FIND_FILE(LIBSSH_INCUDE_FILE NAMES libssh/libssh.h)
      cmake_path(GET LIBSSH_INCUDE_FILE PARENT_PATH LIBSSH_INCLUDE_DIR)
      cmake_path(GET LIBSSH_INCLUDE_DIR PARENT_PATH LIBSSH_INCLUDE_DIR)
      MESSAGE(STATUS "LIBSSH include dir: ${LIBSSH_INCLUDE_DIR}")
      INCLUDE_DIRECTORIES(${LIBSSH_INCLUDE_DIR})
    ENDIF()
    get_target_property(SSH_IMPORTED_LOCATION ssh LOCATION)
    MESSAGE(STATUS "LIBSSH library file: ${SSH_IMPORTED_LOCATION}")
  ENDIF()
ENDIF()

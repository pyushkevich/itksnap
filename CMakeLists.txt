#--------------------------------------------------------------------------------
# PROJECT: SNAP                             
#--------------------------------------------------------------------------------
# This CMake file is modeled after QtTest example project from
# http://www.cmake.org/Wiki/BundleUtilitiesExample

#--------------------------------------------------------------------------------
# CMAKE PRELIMINARIES                       
#--------------------------------------------------------------------------------
cmake_minimum_required(VERSION 3.16)
set(CMAKE_CXX_STANDARD 17)
set(CMAKE_CXX_STANDARD_REQUIRED ON)

cmake_policy(SET CMP0026 NEW)
cmake_policy(SET CMP0077 NEW)

#--------------------------------------------------------------------------------
# PROJECT DEFINITION
#--------------------------------------------------------------------------------
PROJECT(SNAP)
SET(CMAKE_MODULE_PATH ${SNAP_SOURCE_DIR}/CMake)

OPTION(BUILD_SHARED_LIBS "Build shared (dynamic) libraries" OFF)
MARK_AS_ADVANCED(BUILD_SHARED_LIBS)

#--------------------------------------------------------------------------------
# MACROS
#--------------------------------------------------------------------------------C
# Get today's date (see http://cmake.3232098.n2.nabble.com/How-to-get-the-current-date-td5776870.html)
MACRO (TODAY RESULT)
    IF (WIN32)
        EXECUTE_PROCESS(COMMAND powershell -Command "Get-Date -Format 'MM/dd/yyyy'" OUTPUT_VARIABLE ${RESULT})
    ELSEIF(UNIX)
        EXECUTE_PROCESS(COMMAND "date" "+%b %d, %Y" OUTPUT_VARIABLE ${RESULT})
        string(REGEX REPLACE "(...) (..), (....).*" "\\1 \\2, \\3" ${RESULT} ${${RESULT}})
    ELSE (WIN32)
        MESSAGE(SEND_ERROR "date not implemented")
        SET(${RESULT} 000000)
    ENDIF (WIN32)
    string(REPLACE "\n" "" ${RESULT} ${${RESULT}})
    string(REPLACE " " "" ${RESULT} ${${RESULT}})
ENDMACRO (TODAY)

# This macro is used to install binary targets.
MACRO(SNAP_INSTALL_GUI NAME CLI_NAME CLI_OPTS)

  IF(APPLE)

    # Install the actual executable
    INSTALL(TARGETS ${NAME} DESTINATION ../MacOS COMPONENT Runtime)

    # Create a caller .sh
    SET(EXENAME "MacOS/${NAME}")
    SET(EXEOPTS "${CLI_OPTS}")
    CONFIGURE_FILE(${SNAP_SOURCE_DIR}/Utilities/MacOS/BundleResources/execaller.sh ${SNAP_BINARY_DIR}/MacOS/Scripts/${CLI_NAME} @ONLY)
    INSTALL(FILES
            ${SNAP_BINARY_DIR}/MacOS/Scripts/${CLI_NAME}
            DESTINATION ../bin COMPONENT Runtime
            PERMISSIONS OWNER_EXECUTE OWNER_WRITE OWNER_READ
                        GROUP_EXECUTE GROUP_READ)
  ELSE()

    INSTALL(TARGETS ${NAME} DESTINATION bin COMPONENT Runtime)

  ENDIF()

ENDMACRO()

# Install path for command-line tools
IF(APPLE)
  SET(SNAP_CLI_INSTALL_PATH "../bin")
ELSE()
  SET(SNAP_CLI_INSTALL_PATH "bin")
ENDIF()

# The commented out code below is useful for debugging, it prints all variables in cache
### get_cmake_property(_variableNames VARIABLES)
### foreach (_variableName ${_variableNames})
###     message(STATUS "${_variableName}=${${_variableName}}")
### endforeach()


#--------------------------------------------------------------------------------
# VERSION INFORMATION                       
#--------------------------------------------------------------------------------
# On SNAP versions.
# =================
# The SNAP version consists of four fields: major, minor, patch and qualifier
# for example, version 1.7.3-beta has major version 1, minor version 7, patch 3
# and qualifier "-beta". Major, minor and patch must be numbers, but the qualifier
# is an arbitrary string and may be blank. 

# These four fields should be modified when versions change
SET(SNAP_VERSION_MAJOR 4)
SET(SNAP_VERSION_MINOR 6)
SET(SNAP_VERSION_PATCH 2)
SET(SNAP_VERSION_QUALIFIER "-alpha.1")

# These fields should also be modified each time
SET(SNAP_VERSION_RELEASE_DATE "20261124")
SET(SNAP_VERSION_RELEASE_DATE_FORMATTED "Nov 24, 2026")

# This field should only change when the format of the settings files changes
# in a non backwards-compatible way
SET(SNAP_VERSION_LAST_COMPATIBLE_RELEASE_DATE "20131201")

# This should not need to change
SET(SNAP_VERSION_FULL 
  "${SNAP_VERSION_MAJOR}.${SNAP_VERSION_MINOR}.${SNAP_VERSION_PATCH}${SNAP_VERSION_QUALIFIER}")

# Get today's date (see http://cmake.3232098.n2.nabble.com/How-to-get-the-current-date-td5776870.html)
TODAY(SNAP_VERSION_COMPILE_DATE)

# Get the current git hash
list(APPEND CMAKE_MODULE_PATH "${CMAKE_CURRENT_SOURCE_DIR}/CMake/rpavlik/")
include(GetGitRevisionDescription)
get_git_head_revision(GIT_REFSPEC SNAP_VERSION_GIT_SHA1)

# Get the current git branch
include(GitBranch)
get_git_branch(SNAP_VERSION_GIT_BRANCH)
get_git_commit_date(${SNAP_VERSION_GIT_BRANCH} SNAP_VERSION_GIT_TIMESTAMP)

# Print the Git information
MESSAGE(STATUS "ITK-SNAP Git Info:")
MESSAGE(STATUS "  Branch : ${SNAP_VERSION_GIT_BRANCH}")
MESSAGE(STATUS "  SHA    : ${SNAP_VERSION_GIT_SHA1}")
MESSAGE(STATUS "  Date   : ${SNAP_VERSION_GIT_TIMESTAMP}")

#--------------------------------------------------------------------------------
# ENSURE THAT SUBMODULES HAVE BEEN INITIALIZED AND UPDATED
#--------------------------------------------------------------------------------
if(NOT EXISTS "${SNAP_SOURCE_DIR}/Submodules/c3d/CMakeLists.txt")
  MESSAGE(SEND_ERROR "Submodule c3d has not been initialized/updated. Git users, see README.git")
endif()

if(NOT EXISTS "${SNAP_SOURCE_DIR}/Submodules/greedy/CMakeLists.txt")
  MESSAGE(SEND_ERROR "Submodule greedy has not been initialized/updated. Git users, see README.git")
endif()

#--------------------------------------------------------------------------------
# FIND PACKAGES IF BUILDING OUTSIDE INSIGHTAPPLICATIONS 
#--------------------------------------------------------------------------------

IF(DEFINED InsightApplications_SOURCE_DIR)
  SET(BUILD_OUTSIDE_INSIGHT_APPLICATIONS FALSE CACHE BOOL 
    "Is SNAP being built separate from InsightApplications?")
ELSE(DEFINED InsightApplications_SOURCE_DIR)
  SET(BUILD_OUTSIDE_INSIGHT_APPLICATIONS TRUE CACHE BOOL 
    "Is SNAP being built separate from InsightApplications?")
ENDIF(DEFINED InsightApplications_SOURCE_DIR)			

IF( BUILD_OUTSIDE_INSIGHT_APPLICATIONS )
  INCLUDE(${SNAP_SOURCE_DIR}/CMake/standalone.cmake)
ENDIF( BUILD_OUTSIDE_INSIGHT_APPLICATIONS )

#--------------------------------------------------------------------------------
# CPACK PACKAGE NAME
# Create a complete name for the package, including the system information
# (Shamelessly stolen from ParaView's CMakeLists.txt)
#--------------------------------------------------------------------------------
# *** THIS CODE MUST APPEAR BEFORE CALLING CONFIGURE_FILE on SNAPCommon.cxx ***
#--------------------------------------------------------------------------------

SET(CPACK_SOURCE_PACKAGE_FILE_NAME "itksnap-${SNAP_VERSION_FULL}")

# The system part of the package name is <os>-<arch>, e.g. windows-x64,
# macos-arm64, linux-arm64. Each platform names the same architecture
# differently (AMD64, x86_64; ARM64, arm64, aarch64), so map them to the
# names that users know.
IF(NOT DEFINED CPACK_SYSTEM_NAME)
  IF(WIN32)
    SET(_snap_os windows)
  ELSEIF(APPLE)
    SET(_snap_os macos)
  ELSE()
    STRING(TOLOWER "${CMAKE_SYSTEM_NAME}" _snap_os)
  ENDIF()

  SET(_snap_arch ${CMAKE_SYSTEM_PROCESSOR})
  IF(APPLE AND CMAKE_OSX_ARCHITECTURES)
    LIST(LENGTH CMAKE_OSX_ARCHITECTURES _length)
    IF(_length GREATER 1)
      SET(_snap_arch universal)
    ELSE()
      SET(_snap_arch ${CMAKE_OSX_ARCHITECTURES})
    ENDIF()
  ENDIF()
  STRING(TOLOWER "${_snap_arch}" _snap_arch)
  IF(_snap_arch MATCHES "^(amd64|x86_64|x64)$")
    SET(_snap_arch x64)
  ELSEIF(_snap_arch MATCHES "^(arm64|aarch64)$")
    SET(_snap_arch arm64)
  ELSEIF(_snap_arch MATCHES "^(x86|i[3-6]86)$")
    SET(_snap_arch x86)
  ENDIF()

  SET(CPACK_SYSTEM_NAME ${_snap_os}-${_snap_arch})
ENDIF()

# If this is an OSMESA enabled build, add that to the name
OPTION(SNAP_USE_OSMESA "Use off-screen software OpenGL rendering in ITK-SNAP" OFF)
IF(SNAP_USE_OSMESA)
  MESSAGE(STATUS "Building ITKSNAP with OSMESA support")
  SET(CPACK_SYSTEM_NAME "${CPACK_SYSTEM_NAME}-osmesa")
ENDIF()

SET(CPACK_PACKAGE_FILE_NAME "${CPACK_SOURCE_PACKAGE_FILE_NAME}-${CPACK_SYSTEM_NAME}")

# Additional CPack resources
SET(CPACK_RESOURCE_FILE_LICENSE "${SNAP_SOURCE_DIR}/COPYING")

# Package version and vendor. Without these, CPack falls back to its defaults
# (0.1.1 and "Humanity"), which the NSIS installer writes to Add/Remove Programs
SET(CPACK_PACKAGE_VERSION "${SNAP_VERSION_FULL}")
SET(CPACK_PACKAGE_VERSION_MAJOR "${SNAP_VERSION_MAJOR}")
SET(CPACK_PACKAGE_VERSION_MINOR "${SNAP_VERSION_MINOR}")
SET(CPACK_PACKAGE_VERSION_PATCH "${SNAP_VERSION_PATCH}")
SET(CPACK_PACKAGE_VENDOR "itksnap.org")

#--------------------------------------------------------------------------------
# SOURCE FILE SPECIFICATION                 
#--------------------------------------------------------------------------------

# One of the files needs to be configured (to insert version info)
CONFIGURE_FILE(
  ${SNAP_SOURCE_DIR}/Common/SNAPCommon.cxx.in
  ${SNAP_BINARY_DIR}/SNAPCommon.cxx @ONLY IMMEDIATE)

# The part of the source code devoted to the SNAP application logic
# is organized into a separate library
SET(LOGIC_CXX
  ${SNAP_BINARY_DIR}/SNAPCommon.cxx
  Common/AbstractModel.cxx
  Common/StdoutProgressDelegate.cxx
  Common/StdoutSSHAuthDelegate.cxx
  Common/AbstractPropertyContainerModel.cxx
  Common/AffineTransformHelper.cxx
  Common/ColorLabelPropertyModel.cxx
  Common/CommandLineArgumentParser.cxx
  Common/EventBucket.cxx
  Common/ExtendedGDCMSerieHelper.cxx
  Common/HistoryManager.cxx
  Common/IPCHandler.cxx
  Common/IRISException.cxx
  Common/MultiFrameDicomSeriesSorter.cxx
  Common/Rebroadcaster.cxx
  Common/Registry.cxx
  Common/SNAPEvents.cxx
  Common/SystemInterface.cxx
  Common/TagList.cxx
  Common/ITKExtras/itkVoxBoCUBImageIO.cxx
  Common/ITKExtras/itkVoxBoCUBImageIOFactory.cxx
  Common/JSon/jsoncpp.cpp
  Logic/Common/ColorLabelTable.cxx
  Logic/Common/ColorMap.cxx
  Logic/Common/ColorMapPresetManager.cxx
  Logic/Common/ImageCoordinateGeometry.cxx
  Logic/Common/ImageCoordinateTransform.cxx
  Logic/Common/IRISDisplayGeometry.cxx
  Logic/Common/LabelUseHistory.cxx
  Logic/Common/MetaDataAccess.cxx
  Logic/Common/SegmentationStatistics.cxx
  Logic/Common/SNAPAppearanceSettings.cxx
  Logic/Common/SNAPRegistryIO.cxx
  Logic/Common/SNAPSegmentationROISettings.cxx
  Logic/Framework/DefaultBehaviorSettings.cxx
  Logic/Framework/GenericImageData.cxx
  Logic/Framework/GlobalState.cxx
  Logic/Framework/ImageAnnotationData.cxx
  Logic/Framework/ImageIODelegates.cxx
  Logic/Framework/IRISApplication.cxx
  Logic/Framework/IRISImageData.cxx
  Logic/Framework/LayerIterator.cxx
  Logic/Framework/SNAPImageData.cxx
  Logic/Framework/TimePointProperties.cxx
  Logic/Framework/UndoDataManager_LabelType.cxx
  Logic/ImageWrapper/DisplayMappingPolicy.cxx
  Logic/ImageWrapper/ImageWrapperBase.cxx
  Logic/ImageWrapper/ImageWrapper.cxx
  Logic/ImageWrapper/LabelImageWrapper.cxx
  Logic/ImageWrapper/FlywheelRemoteImageSource.cxx
  Logic/ImageWrapper/GuidedNativeImageIO.cxx
  Logic/ImageWrapper/ImageIORemote.cxx
  Logic/ImageWrapper/RemoteFileCache.cxx
  Logic/ImageWrapper/RemoteResourceSettings.cxx
  Logic/ImageWrapper/SSHConnectionPool.cxx
  Logic/ImageWrapper/VTIImageIO.cxx
  Logic/ImageWrapper/MultiChannelDisplayMode.cxx
  Logic/ImageWrapper/MeshDisplayMappingPolicy.cxx
  Logic/ImageWrapper/ScalarImageHistogram.cxx
  Logic/ImageWrapper/ScalarImageWrapper.cxx
  Logic/ImageWrapper/VectorImageWrapper.cxx
  Logic/ImageWrapper/WrapperBase.cxx
  Logic/LevelSet/SnakeParameters.cxx
  Logic/LevelSet/SnakeParametersPreviewPipeline.cxx
  Logic/Mesh/ActorPool.cxx
  Logic/Mesh/AllPurposeProgressAccumulator.cxx
  Logic/Mesh/GuidedMeshIO.cxx
  Logic/Mesh/ImageMeshLayers.cxx
  Logic/Mesh/MultiLabelMeshPipeline.cxx
  Logic/Mesh/LevelSetMeshPipeline.cxx
  Logic/Mesh/LevelSetMeshWrapper.cxx
  Logic/Mesh/MeshDataArrayProperty.cxx
  Logic/Mesh/MeshIODelegates.cxx
  Logic/Mesh/MeshManager.cxx
  Logic/Mesh/MeshOptions.cxx
  Logic/Mesh/MeshWrapperBase.cxx
  Logic/Mesh/SegmentationMeshWrapper.cxx
  Logic/Mesh/StandaloneMeshWrapper.cxx
  Logic/Mesh/VTKMeshPipeline.cxx
  Logic/Preprocessing/EdgePreprocessingSettings.cxx
  Logic/Preprocessing/PreprocessingFilterConfigTraits.cxx
  Logic/Preprocessing/ThresholdSettings.cxx
  Logic/Preprocessing/GMM/EMGaussianMixtures.cxx
  Logic/Preprocessing/GMM/Gaussian.cxx
  Logic/Preprocessing/GMM/GaussianMixtureModel.cxx
  Logic/Preprocessing/GMM/KMeansPlusPlus.cxx
  Logic/Preprocessing/GMM/UnsupervisedClustering.cxx
  Logic/Preprocessing/RFClassificationEngine.cxx
  Logic/Preprocessing/Texture/MomentTextures.cxx
  Logic/Slicing/IntensityCurveVTK.cxx
  Logic/Slicing/IntensityToColorLookupTableImageFilter.cxx
  Logic/Slicing/ColorLookupTable.cxx
  Logic/Slicing/LookupTableIntensityMappingFilter.cxx
  Logic/Slicing/RGBALookupTableIntensityMappingFilter.cxx
  Logic/WorkspaceAPI/CSVParser.cxx
  Logic/WorkspaceAPI/FormattedTable.cxx
  Logic/WorkspaceAPI/RESTClient.cxx
  Logic/WorkspaceAPI/SSHConnector.cxx
  Logic/WorkspaceAPI/SSHLogin.cxx
  Logic/WorkspaceAPI/SSHTunnel.cxx
  Logic/WorkspaceAPI/WorkspaceAPI.cxx
)

# The headers for the Logic code
SET(LOGIC_HEADERS
  Common/AbstractModel.h
  Common/AbstractProgressDelegate.h
  Common/AbstractPropertyContainerModel.h
  Common/AbstractSSHAuthDelegate.h
  Common/AffineTransformHelper.h
  Common/ColorLabelPropertyModel.h
  Common/CommandLineArgumentParser.h
  Common/Credits.h
  Common/ExtendedGDCMSerieHelper.h
  Common/HistoryManager.h
  Common/ImageFunctions.h
  Common/IPCHandler.h
  Common/IRISException.h
  Common/IRISVectorTypes.h
  Common/IRISVectorTypes.txx
  Common/IRISVectorTypesToITKConversion.h
  Common/ITKExtras/itkBinaryDiamondStructuringElement.h
  Common/ITKExtras/itkBinaryDiamondStructuringElement.txx
  Common/ITKExtras/itkCoxDeBoorBSplineKernelFunction.h
  Common/ITKExtras/itkCoxDeBoorBSplineKernelFunction.txx
  Common/ITKExtras/itkParallelSparseFieldLevelSetImageFilterBugFix.h
  Common/ITKExtras/itkParallelSparseFieldLevelSetImageFilterBugFix.txx
  Common/ITKExtras/itkTopologyPreservingDigitalSurfaceEvolutionImageFilter.h
  Common/ITKExtras/itkTopologyPreservingDigitalSurfaceEvolutionImageFilter.txx
  Common/ITKExtras/itkVoxBoCUBImageIO.h
  Common/ITKExtras/itkVoxBoCUBImageIOFactory.h
  Common/JSon/json/json.h
  Common/JSon/json/json-forwards.h
  Common/MultiFrameDicomSeriesSorter.h
  Common/PresetManager.h
  Common/PresetManager.hxx
  Common/PropertyModel.h
  Common/Rebroadcaster.h
  Common/Registry.h
  Common/SNAPBorlandDummyTypes.h
  Common/SNAPCommon.h
  Common/SNAPExportITKToVTK.h
  Common/SNAPEvents.h
  Common/StdoutProgressDelegate.h
  Common/StdoutSSHAuthDelegate.h
  Common/SystemInterface.h
  Common/TagList.h
  Logic/Common/BrushWatershedPipeline.hxx
  Logic/Common/ColorLabel.h
  Logic/Common/ColorLabelTable.h
  Logic/Common/ColorMap.h
  Logic/Common/ColorMapPresetManager.h
  Logic/Common/ImageCoordinateGeometry.h
  Logic/Common/ImageCoordinateTransform.h
  Logic/Common/IRISDisplayGeometry.h
  Logic/Common/LabelUseHistory.h
  Logic/Common/SegmentationStatistics.h
  Logic/Common/ImageRayIntersectionFinder.h
  Logic/Common/ImageRayIntersectionFinder.txx
  Logic/Common/MetaDataAccess.h
  Logic/Common/SNAPAppearanceSettings.h
  Logic/Common/SNAPRegistryIO.h
  Logic/Common/SNAPSegmentationROISettings.h
  Logic/Framework/DefaultBehaviorSettings.h
  Logic/Framework/GenericImageData.h
  Logic/Framework/GlobalState.h
  Logic/Framework/ImageAnnotationData.h
  Logic/Framework/ImageIODelegates.h
  Logic/Framework/IRISApplication.h
  Logic/Framework/IRISImageData.h
  Logic/Framework/LayerAssociation.h
  Logic/Framework/LayerAssociation.txx
  Logic/Framework/LayerIterator.h
  Logic/Framework/SegmentationUpdateIterator.h
  Logic/Framework/SNAPImageData.h
  Logic/Framework/TimePointProperties.h
  Logic/Framework/UndoDataManager.h
  Logic/Framework/UndoDataManager.txx
  Logic/ImageWrapper/DisplayMappingPolicy.h
  Logic/ImageWrapper/FlywheelRemoteImageSource.h
  Logic/ImageWrapper/GuidedNativeImageIO.h
  Logic/ImageWrapper/ImageIORemote.h
  Logic/ImageWrapper/RemoteFileCache.h
  Logic/ImageWrapper/RemoteResourceSettings.h
  Logic/ImageWrapper/VTIImageIO.h
  Logic/ImageWrapper/ImageWrapper.h
  Logic/ImageWrapper/ImageWrapperBase.h
  Logic/ImageWrapper/ImageWrapperTraits.h
  Logic/ImageWrapper/IncreaseDimensionImageFilter.h
  Logic/ImageWrapper/IncreaseDimensionImageFilter.txx
  Logic/ImageWrapper/InputSelectionImageFilter.h
  Logic/ImageWrapper/InputSelectionImageFilter.txx
  Logic/ImageWrapper/MultiChannelDisplayMode.h
  Logic/ImageWrapper/MeshDisplayMappingPolicy.h
  Logic/ImageWrapper/VectorToScalarImageAccessor.h
  Logic/ImageWrapper/WrapperBase.h
  Logic/ImageWrapper/SSHConnectionPool.h
  Logic/RLEImage/RLEImage.h
  Logic/RLEImage/RLEImage.txx
  Logic/RLEImage/RLEImageConstIterator.h
  Logic/RLEImage/RLEImageIterator.h
  Logic/RLEImage/RLEImageRegionConstIterator.h
  Logic/RLEImage/RLEImageRegionIterator.h
  Logic/RLEImage/RLEImageScanlineConstIterator.h
  Logic/RLEImage/RLEImageScanlineIterator.h
  Logic/RLEImage/RLERegionOfInterestImageFilter.h
  Logic/RLEImage/RLERegionOfInterestImageFilter.txx
  Logic/RLEImage/RLERowPieces.h
  Logic/ImageWrapper/InputSelectionImageFilter.h
  Logic/ImageWrapper/LabelImageWrapper.h
  Logic/ImageWrapper/LabelToRGBAFilter.h
  Logic/ImageWrapper/NativeIntensityMappingPolicy.h
  Logic/ImageWrapper/ScalarImageHistogram.h
  Logic/ImageWrapper/ScalarImageWrapper.h
  Logic/ImageWrapper/ThreadedHistogramImageFilter.h
  Logic/ImageWrapper/ThreadedHistogramImageFilter.hxx
  Logic/ImageWrapper/VectorImageWrapper.h
  Logic/LevelSet/LevelSetExtensionFilter.h
  Logic/LevelSet/SnakeParametersPreviewPipeline.h
  Logic/LevelSet/SNAPAdvectionFieldImageFilter.h
  Logic/LevelSet/SNAPAdvectionFieldImageFilter.txx
  Logic/LevelSet/SNAPLevelSetDriver.h
  Logic/LevelSet/SNAPLevelSetDriver.txx
  Logic/LevelSet/SNAPLevelSetFunction.h
  Logic/LevelSet/SNAPLevelSetFunction.txx
  Logic/LevelSet/SNAPLevelSetStopAndGoFilter.h
  Logic/LevelSet/SNAPLevelSetStopAndGoFilter.txx
  Logic/LevelSet/SnakeParameters.h
  Logic/Mesh/ActorPool.h
  Logic/Mesh/AllPurposeProgressAccumulator.h
  Logic/Mesh/GuidedMeshIO.h
  Logic/Mesh/ImageMeshLayers.h
  Logic/Mesh/MultiLabelMeshPipeline.h
  Logic/Mesh/LevelSetMeshPipeline.h
  Logic/Mesh/LevelSetMeshWrapper.h
  Logic/Mesh/MeshDataArrayProperty.h
  Logic/Mesh/MeshIODelegates.h
  Logic/Mesh/MeshManager.h
  Logic/Mesh/MeshOptions.h
  Logic/Mesh/MeshWrapperBase.h
  Logic/Mesh/SegmentationMeshWrapper.h
  Logic/Mesh/StandaloneMeshWrapper.h
  Logic/Mesh/VTKMeshPipeline.h
  Logic/Preprocessing/EdgePreprocessingImageFilter.h
  Logic/Preprocessing/EdgePreprocessingImageFilter.txx
  Logic/Preprocessing/EdgePreprocessingSettings.h
  Logic/Preprocessing/GMMClassifyImageFilter.h
  Logic/Preprocessing/GMMClassifyImageFilter.txx
  Logic/Preprocessing/PreprocessingFilterConfigTraits.h
  Logic/Preprocessing/SlicePreviewFilterWrapper.h
  Logic/Preprocessing/SlicePreviewFilterWrapper.txx
  Logic/Preprocessing/SmoothBinaryThresholdImageFilter.h
  Logic/Preprocessing/SmoothBinaryThresholdImageFilter.txx
  Logic/Preprocessing/ThresholdSettings.h
  Logic/Preprocessing/GMM/EMGaussianMixtures.h
  Logic/Preprocessing/GMM/Gaussian.h
  Logic/Preprocessing/GMM/GaussianMixtureModel.h
  Logic/Preprocessing/GMM/KMeansPlusPlus.h
  Logic/Preprocessing/GMM/UnsupervisedClustering.h
  Logic/Preprocessing/Texture/MomentTextures.h
  Logic/Slicing/DrawTriangles.h
  Logic/Slicing/ImageRegionConstIteratorWithIndexOverride.h
  Logic/Slicing/FastLinearInterpolator.h
  Logic/Slicing/IRISSlicer.h
  Logic/Slicing/IRISSlicer.txx
  Logic/Slicing/IRISSlicer_RLE.txx
  Logic/Slicing/IntensityCurveInterface.h
  Logic/Slicing/IntensityCurveVTK.h
  Logic/Slicing/ColorLookupTable.h
  Logic/Slicing/ImageLabelIntegrator.h
  Logic/Slicing/ImageLabelIntegrator.txx
  Logic/Slicing/IntensityToColorLookupTableImageFilter.h
  Logic/Slicing/LookupTableIntensityMappingFilter.h
  Logic/Slicing/NonOrthogonalSlicer.h
  Logic/Slicing/NonOrthogonalSlicer.txx
  Logic/Slicing/NonOrthogonalSlicerWorkerTraits.h
  Logic/Slicing/NonOrthogonalSlicerWorkerTraits.txx
  Logic/Slicing/RGBALookupTableIntensityMappingFilter.h
  Logic/WorkspaceAPI/CSVParser.h
  Logic/WorkspaceAPI/FormattedTable.h
  Logic/WorkspaceAPI/RESTClient.h
  Logic/WorkspaceAPI/SSHConnector.h
  Logic/WorkspaceAPI/SSHLogin.h
  Logic/WorkspaceAPI/SSHTunnel.h
  Logic/WorkspaceAPI/WorkspaceAPI.h
  Common/ITKBinaryWeightedAverage/itkBWAfilter.h
  Common/ITKBinaryWeightedAverage/itkBWAfilter.hxx
  Common/ITKBinaryWeightedAverage/itkComputeInterpolation.h
  Common/ITKBinaryWeightedAverage/itkComputeInterpolation.txx
  Common/ITKBinaryWeightedAverage/itkRFLabelMap.h
  Common/ITKBinaryWeightedAverage/itkRFLabelMap.txx
  Common/ITKBinaryWeightedAverage/itkRandomForest.h
  Common/ITKBinaryWeightedAverage/itkRandomForest.txx
  Common/ITKBinaryWeightedAverage/itkBWAandRFinterpolation.h
  Common/ITKBinaryWeightedAverage/itkBWAandRFinterpolation.hxx
)

# These files have the UI model code, which is GUI-TK independent
SET(UI_GENERIC_CXX
  GUI/Model/AnnotationModel.cxx
  GUI/Model/ColorLabelQuickListModel.cxx
  GUI/Model/ColorMapModel.cxx
  GUI/Model/CursorHistoryModel.cxx
  GUI/Model/CursorInspectionModel.cxx
  GUI/Model/DeepLearningSegmentationModel.cxx
  GUI/Model/DeformationGridModel.cxx
  GUI/Model/DisplayLayoutModel.cxx
  GUI/Model/DistributedSegmentationModel.cxx
  GUI/Model/DLSInteractionModel.cxx
  GUI/Model/DLSMask.cxx
  GUI/Model/DLSObjectInteractionModel.cxx
  GUI/Model/DLSSimpleInteractionModel.cxx
  GUI/Model/Generic3DModel.cxx
  GUI/Model/GenericSliceModel.cxx
  GUI/Model/GlobalPreferencesModel.cxx
  GUI/Model/GlobalUIModel.cxx
  GUI/Model/ImageIOWizardModel.cxx
  GUI/Model/ImageInfoModel.cxx
  GUI/Model/IntensityCurveModel.cxx
  GUI/Model/InteractiveRegistrationModel.cxx
  GUI/Model/InterpolateLabelModel.cxx
  GUI/Model/LabelEditorModel.cxx
  GUI/Model/LabelPickingModel.cxx
  GUI/Model/LayerGeneralPropertiesModel.cxx
  GUI/Model/LayerTableRowModel.cxx
  GUI/Model/LayerSelectionModel.cxx
  GUI/Model/MeshExportModel.cxx
  GUI/Model/MeshImportModel.cxx
  GUI/Model/OrthogonalSliceCursorNavigationModel.cxx
  GUI/Model/PaintbrushModel.cxx
  GUI/Model/PaintbrushSettingsModel.cxx
  GUI/Model/PolygonDrawingModel.cxx
  GUI/Model/PolygonSettingsModel.cxx
  GUI/Model/RegistrationModel.cxx
  GUI/Model/ReorientImageModel.cxx
  GUI/Model/SaveModifiedLayersModel.cxx
  GUI/Model/SliceWindowCoordinator.cxx
  GUI/Model/SmoothLabelsModel.cxx
  GUI/Model/SnakeParameterModel.cxx
  GUI/Model/SnakeROIModel.cxx
  GUI/Model/SnakeROIResampleModel.cxx
  GUI/Model/SnakeWizardModel.cxx
  GUI/Model/StateManagement.cxx
  GUI/Model/SynchronizationModel.cxx
  GUI/Model/UIAction.cxx
  GUI/Model/UIReporterDelegates.cxx
  GUI/Model/VoxelChangeReportModel.cxx
  GUI/Renderer/AbstractRenderer.cxx
  GUI/Renderer/AbstractVTKRenderer.cxx
  GUI/Renderer/AbstractVTKSceneRenderer.cxx
  GUI/Renderer/AnnotationRenderer.cxx
  GUI/Renderer/ColorMapRenderer.cxx
  GUI/Renderer/CrosshairsRenderer.cxx
  GUI/Renderer/DeformationGridRenderer.cxx
  GUI/Renderer/DLSObjectRenderer.cxx
  GUI/Renderer/EdgePreprocessingSettingsRenderer.cxx
  GUI/Renderer/GenericSliceRenderer.cxx
  GUI/Renderer/Generic3DRenderer.cxx
  GUI/Renderer/GMMRenderer.cxx
  GUI/Renderer/IntensityCurveVTKRenderer.cxx
  GUI/Renderer/IntensityUnderCursorRenderer.cxx
  GUI/Renderer/LayerHistogramPlotAssembly.cxx
  GUI/Renderer/OptimizationProgressRenderer.cxx
  GUI/Renderer/OrientationGraphicRenderer.cxx
  GUI/Renderer/PaintbrushRenderer.cxx
  GUI/Renderer/PolygonDrawingRenderer.cxx
  GUI/Renderer/PolygonVTKProp2D.cxx
  GUI/Renderer/RegistrationRenderer.cxx
  GUI/Renderer/SliceWindowDecorationRenderer.cxx
  GUI/Renderer/SnakeParameterPreviewRenderer.cxx
  GUI/Renderer/SnakeROIRenderer.cxx
  GUI/Renderer/SnakeModeRenderer.cxx
  GUI/Renderer/ThresholdSettingsRenderer.cxx
  GUI/Renderer/TexturedRectangleAssembly.cxx
  GUI/Renderer/VTKRenderGeometry.cxx
  GUI/Renderer/Window3DPicker.cxx
  GUI/Renderer/OrientationWidget/Reorient/AbstractScannerHelper.cxx
  GUI/Renderer/OrientationWidget/Reorient/AxesWidget.cxx
  GUI/Renderer/OrientationWidget/Reorient/ScannedHuman.cxx
  GUI/Renderer/OrientationWidget/Reorient/ScanningROI.cxx
  GUI/Renderer/OrientationWidget/Reorient/ReorientProps.cxx
  GUI/Renderer/OrientationWidget/Reorient/PolyDataAlgorithm2ActorPipe.cxx
)

SET(UI_GENERIC_HEADERS
  GUI/Model/AbstractDLSBackend.h
  GUI/Model/AbstractLayerAssociatedModel.h
  GUI/Model/AbstractLayerInfoItemSetDomain.h
  GUI/Model/AnnotationModel.h
  GUI/Model/ColorMapModel.h
  GUI/Model/ColorLabelQuickListModel.h
  GUI/Model/CursorHistoryModel.h
  GUI/Model/CursorInspectionModel.h
  GUI/Model/DeepLearningSegmentationModel.h
  GUI/Model/DeformationGridModel.h
  GUI/Model/DisplayLayoutModel.h
  GUI/Model/DistributedSegmentationModel.h
  GUI/Model/DLSInteractionModel.h
  GUI/Model/DLSMask.h
  GUI/Model/DLSObjectInteractionModel.h
  GUI/Model/DLSSimpleInteractionModel.h
  GUI/Model/Generic3DModel.h
  GUI/Model/GenericSliceModel.h
  GUI/Model/GlobalPreferencesModel.h
  GUI/Model/GlobalUIModel.h
  GUI/Model/ImageInfoModel.h
  GUI/Model/ImageIOWizardModel.h
  GUI/Model/IntensityCurveModel.h
  GUI/Model/InteractiveRegistrationModel.h
  GUI/Model/InterpolateLabelModel.h
  GUI/Model/LabelEditorModel.h
  GUI/Model/LabelPickingModel.h
  GUI/Model/LayerGeneralPropertiesModel.h
  GUI/Model/LayerSelectionModel.h
  GUI/Model/LayerTableRowModel.h
  GUI/Model/MeshExportModel.h
  GUI/Model/MeshImportModel.h
  GUI/Model/OrthogonalSliceCursorNavigationModel.h
  GUI/Model/PaintbrushModel.h
  GUI/Model/PaintbrushSettingsModel.h
  GUI/Model/PolygonSettingsModel.h
  GUI/Model/PolygonDrawingModel.h
  GUI/Model/PropertyValueCondition.h
  GUI/Model/RegistrationModel.h
  GUI/Model/ReorientImageModel.h
  GUI/Model/SaveModifiedLayersModel.h
  GUI/Model/SNAPUIFlag.h
  GUI/Model/SNAPUIFlag.txx
  GUI/Model/SliceWindowCoordinator.h
  GUI/Model/SmoothLabelsModel.h
  GUI/Model/SnakeParameterModel.h
  GUI/Model/SnakeROIModel.h
  GUI/Model/SnakeROIResampleModel.h
  GUI/Model/SnakeWizardModel.h
  GUI/Model/StateManagement.h
  GUI/Model/SynchronizationModel.h
  GUI/Model/UIAction.h
  GUI/Model/UIReporterDelegates.h
  GUI/Model/UIState.h
  GUI/Model/VoxelChangeReportModel.h
  GUI/Renderer/AbstractRenderer.h
  GUI/Renderer/AbstractContextBasedRenderer.h
  GUI/Renderer/AbstractVTKRenderer.h
  GUI/Renderer/AbstractVTKSceneRenderer.h
  GUI/Renderer/AnnotationRenderer.h
  GUI/Renderer/ColorMapRenderer.h
  GUI/Renderer/CrosshairsRenderer.h
  GUI/Renderer/DeformationGridRenderer.h
  GUI/Renderer/DLSObjectRenderer.h
  GUI/Renderer/EdgePreprocessingSettingsRenderer.h
  GUI/Renderer/Generic3DRenderer.h
  GUI/Renderer/GenericSliceRenderer.h
  GUI/Renderer/GMMRenderer.h
  GUI/Renderer/IntensityCurveVTKRenderer.h
  GUI/Renderer/IntensityUnderCursorRenderer.h
  GUI/Renderer/LayerHistogramPlotAssembly.h
  GUI/Renderer/OptimizationProgressRenderer.h
  GUI/Renderer/OrientationGraphicRenderer.h
  GUI/Renderer/PaintbrushRenderer.h
  GUI/Renderer/PolygonDrawingRenderer.h
  GUI/Renderer/PolygonScanConvert.h
  GUI/Renderer/RegistrationRenderer.h
  GUI/Renderer/SliceWindowDecorationRenderer.h
  GUI/Renderer/SnakeParameterPreviewRenderer.h
  GUI/Renderer/SnakeROIRenderer.h
  GUI/Renderer/SnakeModeRenderer.h
  GUI/Renderer/TexturedRectangleAssembly.h
  GUI/Renderer/ThresholdSettingsRenderer.h
  GUI/Renderer/VTKRenderGeometry.h
  GUI/Renderer/Window3DPicker.h
  GUI/Renderer/OrientationWidget/Reorient/AbstractScannerHelper.h
  GUI/Renderer/OrientationWidget/Reorient/AxesWidget.h
  GUI/Renderer/OrientationWidget/Reorient/ScannedHuman.h
  GUI/Renderer/OrientationWidget/Reorient/ScanningROI.h
  GUI/Renderer/OrientationWidget/Reorient/ReorientProps.h
  GUI/Renderer/OrientationWidget/Reorient/PolyDataAlgorithm2ActorPipe.h
)

# These files contain the Qt-specific user interface source code
SET(UI_QT_CXX
  GUI/Qt/Components/AnnotationToolPanel.cxx
  GUI/Qt/Components/CollapsableGroupBox.cxx
  GUI/Qt/Components/ColorLabelQuickListWidget.cxx
  GUI/Qt/Components/ColorMapInspector.cxx
  GUI/Qt/Components/ContrastInspector.cxx
  GUI/Qt/Components/CursorInspector.cxx
  GUI/Qt/Components/DarkModeToolbar.cxx
  GUI/Qt/Components/DLSObjectChoicePopup.cxx
  GUI/Qt/Components/DisplayLayoutInspector.cxx
  GUI/Qt/Components/DICOMListingTable.cxx
  GUI/Qt/Components/ElidedTextWidgets.cxx
  GUI/Qt/Components/FileChooserPanelWithHistory.cxx
  GUI/Qt/Components/FileExistenceCache.cxx
  GUI/Qt/Components/HistoryQListModel.cxx
  GUI/Qt/Components/ImageInfoInspector.cxx
  GUI/Qt/Components/LabelInspector.cxx
  GUI/Qt/Components/LabelMiniInspector.cxx
  GUI/Qt/Components/LabelSelectionButton.cxx
  GUI/Qt/Components/LatentITKEventNotifier.cxx
  GUI/Qt/Components/LayerInspectorRowDelegate.cxx
  GUI/Qt/Components/MetadataInspector.cxx
  GUI/Qt/Components/GeneralLayerInspector.cxx
  GUI/Qt/Components/PaintbrushToolPanel.cxx
  GUI/Qt/Components/PolygonToolPanel.cxx
  GUI/Qt/Components/ProgressReportDialog.cxx
  GUI/Qt/Components/ProgressReportWidget.cxx
  GUI/Qt/Components/QtSSHAuthDelegate.cxx
  GUI/Qt/Components/QActionButton.cxx
  GUI/Qt/Components/QColorButtonWidget.cxx
  GUI/Qt/Components/QDoubleSlider.cxx
  GUI/Qt/Components/QDoubleSliderWithEditor.cxx  
  GUI/Qt/Components/QPainterRenderContext.cxx
  GUI/Qt/Components/QtLocalDeepLearningServerDelegate.cxx
  GUI/Qt/Components/QtFlowLayout.cxx
  GUI/Qt/Components/QtFrameBufferOpenGLWidget.cxx
  GUI/Qt/Components/QtHideOnDeactivateContainer.cxx
  GUI/Qt/Components/QtIPCManager.cxx
  GUI/Qt/Components/QtRendererPlatformSupport.cxx
  GUI/Qt/Components/QtReporterDelegates.cxx
  GUI/Qt/Components/QtTranslationLocale.cxx
  GUI/Qt/Components/QProcessOutputTextWidget.cxx
  GUI/Qt/Components/QtWarningDialog.cxx
  GUI/Qt/Components/QtWidgetActivator.cxx
  GUI/Qt/Components/RecentHistoryItemsView.cxx
  GUI/Qt/Components/SnakeToolROIPanel.cxx
  GUI/Qt/Components/SnakeWizardPanel.cxx
  GUI/Qt/Components/SNAPComponent.cxx
  GUI/Qt/Components/SNAPToolbar.cxx
  GUI/Qt/Components/SNAPQApplication.cxx
  GUI/Qt/Components/SNAPQtCommon.cxx
  GUI/Qt/Components/SNAPQtCommonTranslations.cxx
  GUI/Qt/Components/SegmentationAutosave.cxx
  GUI/Qt/Components/ShortcutKeysWidget.cxx
  GUI/Qt/Components/SliceViewPanel.cxx
  GUI/Qt/Components/SplitToolButton.cxx
  GUI/Qt/Components/SSHTunnelWorkerThread.cxx
  GUI/Qt/Components/SynchronizationInspector.cxx
  GUI/Qt/Components/TagListWidget.cxx
  GUI/Qt/Components/ViewPanel3D.cxx
  GUI/Qt/Components/VoxelIntensityQTableModel.cxx
  GUI/Qt/Components/ZoomInspector.cxx
  GUI/Qt/External/ColorWheel/ColorWheel.cxx
  GUI/Qt/ModelView/GMMTableModel.cxx
  GUI/Qt/View/AnnotationInteractionMode.cxx
  GUI/Qt/View/ColorMapInteractionDelegate.cxx
  GUI/Qt/View/CrosshairsInteractionMode.cxx
  GUI/Qt/View/GenericView3D.cxx
  GUI/Qt/View/InteractionModeClient.cxx
  GUI/Qt/View/QtInteractionDelegateWidget.cxx
  GUI/Qt/View/QtVTKInteractionDelegateWidget.cxx
  GUI/Qt/View/QtVTKRenderWindowBox.cxx
  GUI/Qt/View/PaintbrushInteractionMode.cxx
  GUI/Qt/View/PolygonDrawingInteractionMode.cxx
  GUI/Qt/View/RegistrationInteractionMode.cxx
  GUI/Qt/View/SliceWindowInteractionDelegateWidget.cxx
  GUI/Qt/View/SnakeROIInteractionMode.cxx
  GUI/Qt/View/ThumbnailInteractionMode.cxx
  GUI/Qt/Windows/AboutDialog.cxx
  GUI/Qt/Windows/AnnotationEditDialog.cxx
  GUI/Qt/Windows/DeepLearningInfoDialog.cxx
  GUI/Qt/Windows/DeepLearningServerEditor.cxx
  GUI/Qt/Windows/DeepLearningServerPanel.cxx
  GUI/Qt/Windows/DropActionDialog.cxx
  GUI/Qt/Windows/ExportWorkspaceDialog.cxx
  GUI/Qt/Windows/ImageIODialog.cxx
  GUI/Qt/Windows/ImageIOWizard.cxx
  GUI/Qt/Windows/ImageIOWizard/OverlayRolePage.cxx
  GUI/Qt/Windows/InterpolateLabelsDialog.cxx
  GUI/Qt/Windows/LabelEditorDialog.cxx
  GUI/Qt/Windows/LayerInspectorDialog.cxx
  GUI/Qt/Windows/LayoutReminderDialog.cxx
  GUI/Qt/Windows/LoadTransformationDialog.cxx
  GUI/Qt/Windows/LabelSelectionPopup.cxx
  GUI/Qt/Windows/MainControlPanel.cxx
  GUI/Qt/Windows/MainImageWindow.cxx
  GUI/Qt/Windows/PreferencesDialog.cxx
  GUI/Qt/Windows/QtStyles.cxx
  GUI/Qt/Windows/ReorientImageDialog.cxx
  GUI/Qt/Windows/ResampleDialog.cxx
  GUI/Qt/Windows/SaveModifiedLayersDialog.cxx
  GUI/Qt/Windows/ShortcutsWindow.cxx
  GUI/Qt/Windows/SimpleFileDialogWithHistory.cxx
  GUI/Qt/Windows/SmoothLabelsDialog.cxx
  GUI/Qt/Windows/SnakeParameterDialog.cxx
  GUI/Qt/Windows/SpeedImageDialog.cxx
  GUI/Qt/Windows/SplashPanel.cxx
  GUI/Qt/Windows/StatisticsDialog.cxx
  GUI/Qt/Windows/VoxelChangeReportDialog.cxx
  GUI/Qt/Windows/DSS/DistributedSegmentationDialog.cxx
  GUI/Qt/Windows/DSS/DownloadTicketDialog.cxx
  GUI/Qt/Windows/MeshExportWizard/MeshExportWizard.cxx
  GUI/Qt/Windows/MeshExportWizard/MeshExportModePage.cxx
  GUI/Qt/Windows/MeshExportWizard/MeshExportBrowsePage.cxx
  GUI/Qt/Windows/MeshImportWizard/MeshImportWizard.cxx
  GUI/Qt/Windows/MeshImportWizard/MeshImportFileSelectionPage.cxx
  GUI/Qt/Windows/Registration/RegistrationDialog.cxx
  Testing/GUI/Qt/SNAPTestQt.cxx
)

# The header files for the UI project
SET(UI_MOC_HEADERS
  GUI/Qt/Components/AnnotationToolPanel.h
  GUI/Qt/Components/CollapsableGroupBox.h
  GUI/Qt/Components/ColorLabelQuickListWidget.h
  GUI/Qt/Components/ColorMapInspector.h
  GUI/Qt/Components/ContrastInspector.h
  GUI/Qt/Components/CursorInspector.h
  GUI/Qt/Components/DarkModeToolbar.h
  GUI/Qt/Components/DLSObjectChoicePopup.h
  GUI/Qt/Components/DICOMListingTable.h
  GUI/Qt/Components/DisplayLayoutInspector.h
  GUI/Qt/Components/ElidedTextWidgets.h
  GUI/Qt/Components/FileChooserPanelWithHistory.h
  GUI/Qt/Components/FileExistenceCache.h
  GUI/Qt/Components/HistoryQListModel.h
  GUI/Qt/Components/ImageInfoInspector.h
  GUI/Qt/Components/LabelInspector.h
  GUI/Qt/Components/LabelMiniInspector.h
  GUI/Qt/Components/LabelSelectionButton.h
  GUI/Qt/Components/LatentITKEventNotifier.h
  GUI/Qt/Components/LayerInspectorRowDelegate.h
  GUI/Qt/Components/MetadataInspector.h
  GUI/Qt/Components/GeneralLayerInspector.h
  GUI/Qt/Components/PaintbrushToolPanel.h
  GUI/Qt/Components/PolygonToolPanel.h
  GUI/Qt/Components/ProgressReportDialog.h
  GUI/Qt/Components/ProgressReportWidget.h
  GUI/Qt/Components/QtSSHAuthDelegate.h
  GUI/Qt/Components/QActionButton.h
  GUI/Qt/Components/QColorButtonWidget.h
  GUI/Qt/Components/QDoubleSlider.h
  GUI/Qt/Components/QDoubleSliderWithEditor.h
  GUI/Qt/Components/QtFlowLayout.h
  GUI/Qt/Components/QtHideOnDeactivateContainer.h
  GUI/Qt/Components/QtIPCManager.h
  GUI/Qt/Components/QtLocalDeepLearningServerDelegate.h
  GUI/Qt/Components/QProcessOutputTextWidget.h
  GUI/Qt/Components/QtWarningDialog.h
  GUI/Qt/Components/QtWidgetActivator.h
  GUI/Qt/Components/RecentHistoryItemsView.h
  GUI/Qt/Components/SnakeToolROIPanel.h
  GUI/Qt/Components/SnakeWizardPanel.h
  GUI/Qt/Components/SNAPComponent.h
  GUI/Qt/Components/SNAPToolbar.h
  GUI/Qt/Components/SNAPQApplication.h
  GUI/Qt/Components/SegmentationAutosave.h
  GUI/Qt/Components/ShortcutKeysWidget.h
  GUI/Qt/Components/SliceViewPanel.h
  GUI/Qt/Components/SplitToolButton.h
  GUI/Qt/Components/SNAPQtCommonTranslations.h
  GUI/Qt/Components/SSHTunnelWorkerThread.h
  GUI/Qt/Components/SynchronizationInspector.h
  GUI/Qt/Components/TagListWidget.h
  GUI/Qt/Components/ViewPanel3D.h
  GUI/Qt/Components/VoxelIntensityQTableModel.h
  GUI/Qt/Components/ZoomInspector.h
  GUI/Qt/Coupling/QtWidgetCoupling.h
  GUI/Qt/External/ColorWheel/ColorWheel.h
  GUI/Qt/ModelView/GMMTableModel.h
  GUI/Qt/View/AnnotationInteractionMode.h
  GUI/Qt/View/ColorMapInteractionDelegate.h
  GUI/Qt/View/CrosshairsInteractionMode.h
  GUI/Qt/View/GenericView3D.h
  GUI/Qt/View/QtInteractionDelegateWidget.h
  GUI/Qt/View/QtVTKInteractionDelegateWidget.h
  GUI/Qt/View/QtVTKRenderWindowBox.h
  GUI/Qt/View/PaintbrushInteractionMode.h
  GUI/Qt/View/PolygonDrawingInteractionMode.h
  GUI/Qt/View/RegistrationInteractionMode.h
  GUI/Qt/View/SliceWindowInteractionDelegateWidget.h
  GUI/Qt/View/SnakeROIInteractionMode.h
  GUI/Qt/View/ThumbnailInteractionMode.h
  GUI/Qt/Windows/AboutDialog.h
  GUI/Qt/Windows/AnnotationEditDialog.h
  GUI/Qt/Windows/DeepLearningInfoDialog.h
  GUI/Qt/Windows/DeepLearningServerEditor.h
  GUI/Qt/Windows/DeepLearningServerPanel.h
  GUI/Qt/Windows/DropActionDialog.h
  GUI/Qt/Windows/ExportWorkspaceDialog.h
  GUI/Qt/Windows/ImageIODialog.h
  GUI/Qt/Windows/ImageIOWizard.h
  GUI/Qt/Windows/ImageIOWizard/OverlayRolePage.h
  GUI/Qt/Windows/InterpolateLabelsDialog.h
  GUI/Qt/Windows/LabelEditorDialog.h
  GUI/Qt/Windows/LayerInspectorDialog.h
  GUI/Qt/Windows/LayoutReminderDialog.h
  GUI/Qt/Windows/LabelSelectionPopup.h
  GUI/Qt/Windows/LoadTransformationDialog.h
  GUI/Qt/Windows/MainControlPanel.h
  GUI/Qt/Windows/MainImageWindow.h
  GUI/Qt/Windows/PreferencesDialog.h
  GUI/Qt/Windows/ReorientImageDialog.h
  GUI/Qt/Windows/ResampleDialog.h
  GUI/Qt/Windows/SaveModifiedLayersDialog.h
  GUI/Qt/Windows/ShortcutsWindow.h
  GUI/Qt/Windows/SimpleFileDialogWithHistory.h
  GUI/Qt/Windows/SmoothLabelsDialog.h
  GUI/Qt/Windows/SnakeParameterDialog.h
  GUI/Qt/Windows/SpeedImageDialog.h
  GUI/Qt/Windows/SplashPanel.h
  GUI/Qt/Windows/StatisticsDialog.h
  GUI/Qt/Windows/VoxelChangeReportDialog.h
  GUI/Qt/Windows/DSS/DistributedSegmentationDialog.h
  GUI/Qt/Windows/DSS/DownloadTicketDialog.h
  GUI/Qt/Windows/MeshExportWizard/MeshExportWizard.h
  GUI/Qt/Windows/MeshExportWizard/MeshExportModePage.h
  GUI/Qt/Windows/MeshExportWizard/MeshExportBrowsePage.h
  GUI/Qt/Windows/MeshImportWizard/MeshImportWizard.h
  GUI/Qt/Windows/MeshImportWizard/MeshImportFileSelectionPage.h
  GUI/Qt/Windows/Registration/RegistrationDialog.h
  Testing/GUI/Qt/SNAPTestQt.h
)

# These UI headers don't need to be MOC'd
SET(UI_NONMOC_HEADERS
  GUI/Qt/Components/DeepLearningConnectionStatusCouplingTraits.h
  GUI/Qt/Components/ProcessEventsITKCommand.h
  GUI/Qt/Components/QPainterRenderContext.h
  GUI/Qt/Components/QtCursorOverride.h
  GUI/Qt/Components/QtProgressDelegate.h
  GUI/Qt/Components/QtFrameBufferOpenGLWidget.h
  GUI/Qt/Components/QtRendererPlatformSupport.h
  GUI/Qt/Components/QtReporterDelegates.h
  GUI/Qt/Components/QtTranslationLocale.h
  GUI/Qt/Components/SNAPQtCommon.h
  GUI/Qt/Coupling/TagListWidgetCoupling.h
  GUI/Qt/Coupling/QtAbstractButtonCoupling.h
  GUI/Qt/Coupling/QtAbstractItemViewCoupling.h
  GUI/Qt/Coupling/QtActionCoupling.h
  GUI/Qt/Coupling/QtCheckBoxCoupling.h
  GUI/Qt/Coupling/QtColorWheelCoupling.h
  GUI/Qt/Coupling/QtComboBoxCoupling.h
  GUI/Qt/Coupling/QtDoubleSliderWithEditorCoupling.h
  GUI/Qt/Coupling/QtDoubleSpinBoxCoupling.h
  GUI/Qt/Coupling/QtLabelCoupling.h
  GUI/Qt/Coupling/QtLineEditCoupling.h
  GUI/Qt/Coupling/QtListWidgetCoupling.h
  GUI/Qt/Coupling/QtProgressBarCoupling.h
  GUI/Qt/Coupling/QtRadioButtonCoupling.h
  GUI/Qt/Coupling/QtScrollbarCoupling.h
  GUI/Qt/Coupling/QtSliderCoupling.h
  GUI/Qt/Coupling/QtSpinBoxCoupling.h
  GUI/Qt/Coupling/QtTableWidgetCoupling.h
  GUI/Qt/Coupling/QtWidgetArrayCoupling.h
  GUI/Qt/Coupling/QtWidgetCoupling.h
)

SET(UI_FORMS
  GUI/Qt/Components/AnnotationToolPanel.ui
  GUI/Qt/Components/CollapsableGroupBox.ui
  GUI/Qt/Components/ColorMapInspector.ui
  GUI/Qt/Components/ContrastInspector.ui
  GUI/Qt/Components/CursorInspector.ui
  GUI/Qt/Components/DLSObjectChoicePopup.ui
  GUI/Qt/Components/DisplayLayoutInspector.ui
  GUI/Qt/Components/FileChooserPanelWithHistory.ui
  GUI/Qt/Components/ImageInfoInspector.ui
  GUI/Qt/Components/LabelInspector.ui
  GUI/Qt/Components/LabelMiniInspector.ui
  GUI/Qt/Components/LayerInspectorRowDelegate.ui
  GUI/Qt/Components/MetadataInspector.ui
  GUI/Qt/Components/GeneralLayerInspector.ui
  GUI/Qt/Components/PaintbrushToolPanel.ui
  GUI/Qt/Components/PolygonToolPanel.ui
  GUI/Qt/Components/QDoubleSliderWithEditor.ui
  GUI/Qt/Components/QtWarningDialog.ui
  GUI/Qt/Components/RecentHistoryItemsView.ui
  GUI/Qt/Components/SliceViewPanel.ui
  GUI/Qt/Components/SnakeToolROIPanel.ui
  GUI/Qt/Components/SnakeWizardPanel.ui
  GUI/Qt/Components/SynchronizationInspector.ui
  GUI/Qt/Components/ViewPanel3D.ui
  GUI/Qt/Components/ZoomInspector.ui
  GUI/Qt/Windows/AboutDialog.ui
  GUI/Qt/Windows/AnnotationEditDialog.ui
  GUI/Qt/Windows/DeepLearningInfoDialog.ui
  GUI/Qt/Windows/DeepLearningServerEditor.ui
  GUI/Qt/Windows/DeepLearningServerPanel.ui
  GUI/Qt/Windows/DropActionDialog.ui
  GUI/Qt/Windows/ExportWorkspaceDialog.ui
  GUI/Qt/Windows/ImageIODialog.ui
  GUI/Qt/Windows/ImageIOWizard/OverlayRolePage.ui
  GUI/Qt/Windows/InterpolateLabelsDialog.ui
  GUI/Qt/Windows/LabelEditorDialog.ui
  GUI/Qt/Windows/LayerInspectorDialog.ui
  GUI/Qt/Windows/LayoutReminderDialog.ui
  GUI/Qt/Windows/LabelSelectionPopup.ui
  GUI/Qt/Windows/LoadTransformationDialog.ui
  GUI/Qt/Windows/MainControlPanel.ui
  GUI/Qt/Windows/MainImageWindow.ui
  GUI/Qt/Windows/PreferencesDialog.ui
  GUI/Qt/Windows/ReorientImageDialog.ui
  GUI/Qt/Windows/ResampleDialog.ui
  GUI/Qt/Windows/SaveModifiedLayersDialog.ui
  GUI/Qt/Windows/ShortcutsWindow.ui
  GUI/Qt/Windows/SimpleFileDialogWithHistory.ui
  GUI/Qt/Windows/SmoothLabelsDialog.ui
  GUI/Qt/Windows/SnakeParameterDialog.ui
  GUI/Qt/Windows/SpeedImageDialog.ui
  GUI/Qt/Windows/SplashPanel.ui
  GUI/Qt/Windows/StatisticsDialog.ui
  GUI/Qt/Windows/VoxelChangeReportDialog.ui
  GUI/Qt/Windows/DSS/DistributedSegmentationDialog.ui
  GUI/Qt/Windows/DSS/DownloadTicketDialog.ui
  GUI/Qt/Windows/MeshExportWizard/MeshExportWizard.ui
  GUI/Qt/Windows/MeshExportWizard/MeshExportModePage.ui
  GUI/Qt/Windows/MeshExportWizard/MeshExportBrowsePage.ui
  GUI/Qt/Windows/MeshImportWizard/MeshImportWizard.ui
  GUI/Qt/Windows/MeshImportWizard/MeshImportFileSelectionPage.ui
  GUI/Qt/Windows/Registration/RegistrationDialog.ui
)

SET(UI_RESOURCES
  GUI/Qt/Resources/SNAPResources.qrc
  GUI/Qt/Resources/SNAPResources_Linux.qrc
  GUI/Qt/Resources/SNAPResources_MacOS.qrc
  GUI/Qt/Resources/SNAPResources_Windows.qrc
  Testing/GUI/Qt/TestingScripts.qrc
)

# The source code for ITK-SNAP testing project
SET(TESTING_CXX
  Testing/Logic/TestMain.cxx
  Testing/Logic/SNAPTestDriver.cxx
)

# The source code for the tutorial test
SET(TESTING_TUTORIAL_CXX
  Testing/Logic/TutorialTest.cxx
)

# The headers for the testing code
SET(TESTING_HEADERS
  Testing/Logic/SNAPTestDriver.h
  Testing/Logic/TestBase.h
  Testing/Logic/TestCompareLevelSets.h
  Testing/Logic/TestImageWrapper.h
)

#--------------------------------------------------------------------------------
# Specify include path
#--------------------------------------------------------------------------------

# These are the syetem include directories
SET(SNAP_SYSTEM_INCLUDE_DIRS
  ${ITK_DIR}/Utilities/zlib
  ${SNAP_BINARY_DIR}
  ${OPENGL_INCLUDE_PATH}
  ${SNAP_QT_INCLUDE_DIRS})

# Due to a limitation in Visual studio 6.0 on the length of include directories
# that can be specified, (here we are including all the include directories from
# ITK, VTK, FLTK and SNAP), if the compiler is VS6, we copy the SNAP source files
# to a single path in the binary tree to cut down on the number of
# INCLUDE_DIRECTORIES
IF( CMAKE_GENERATOR MATCHES "Visual Studio 6" )
  FILE( GLOB_RECURSE SNAP_GLOBBED_CXX "${SNAP_SOURCE_DIR}/*.cxx" )
  FILE( GLOB_RECURSE SNAP_GLOBBED_H "${SNAP_SOURCE_DIR}/*.h" )
  FILE( GLOB_RECURSE SNAP_GLOBBED_TXX "${SNAP_SOURCE_DIR}/*.txx" )
  SET(SNAP_SOURCES ${SNAP_GLOBBED_CXX} ${SNAP_GLOBBED_H} ${SNAP_GLOBBED_TXX})
  MAKE_DIRECTORY( "${SNAP_BINARY_DIR}/src" )
  SET( CONFIGURED_SOURCE_DIRECTORY "${SNAP_BINARY_DIR}/src" )
  FOREACH( SourceFile ${SNAP_SOURCES} )
    GET_FILENAME_COMPONENT( CONFIGURED_SOURCE_FILE ${SourceFile} NAME )
    SET( CONFIGURED_SOURCE_FILE "${CONFIGURED_SOURCE_DIRECTORY}/${CONFIGURED_SOURCE_FILE}" )
    CONFIGURE_FILE( ${SourceFile} ${CONFIGURED_SOURCE_FILE} COPYONLY IMMEDIATE )
  ENDFOREACH( SourceFile )
  SET(SNAP_INCLUDE_DIRS 
    ${CONFIGURED_SOURCE_DIRECTORY}
    ${SNAP_SYSTEM_INCLUDE_DIRS})

ELSE( CMAKE_GENERATOR MATCHES "Visual Studio 6" )

  # Include directories
  SET(SNAP_INCLUDE_DIRS
    ${SNAP_SOURCE_DIR}/Common
    ${SNAP_SOURCE_DIR}/Common/tdigest_apache/
    ${SNAP_SOURCE_DIR}/Common/ITKExtras
    ${SNAP_SOURCE_DIR}/Common/JSon
    ${SNAP_SOURCE_DIR}/Common/ITKBinaryWeightedAverage
    ${SNAP_SOURCE_DIR}/Logic
    ${SNAP_SOURCE_DIR}/Logic/Common
    ${SNAP_SOURCE_DIR}/Logic/Framework
    ${SNAP_SOURCE_DIR}/Logic/ImageWrapper
    ${SNAP_SOURCE_DIR}/Logic/LevelSet
    ${SNAP_SOURCE_DIR}/Logic/Mesh
    ${SNAP_SOURCE_DIR}/Logic/Preprocessing
    ${SNAP_SOURCE_DIR}/Logic/Preprocessing/GMM
    ${SNAP_SOURCE_DIR}/Logic/Preprocessing/Texture
    ${SNAP_SOURCE_DIR}/Logic/RLEImage
    ${SNAP_SOURCE_DIR}/Logic/Slicing
    ${SNAP_SOURCE_DIR}/Logic/WorkspaceAPI
    ${SNAP_SOURCE_DIR}/Submodules/c3d
    ${SNAP_SOURCE_DIR}/Submodules/c3d/itkextras
    ${SNAP_SOURCE_DIR}/Submodules/c3d/itkextras/RandomForest
    ${SNAP_SOURCE_DIR}/Submodules/c3d/itkextras/PovRayIO
    ${SNAP_SOURCE_DIR}/Submodules/c3d/api
    ${SNAP_SOURCE_DIR}/Submodules/c3d/adapters
    ${SNAP_SOURCE_DIR}/Submodules/greedy/src
    ${SNAP_SOURCE_DIR}/Submodules/greedy/src/ITKFilters/include
    ${SNAP_SOURCE_DIR}/GUI
    ${SNAP_SOURCE_DIR}/GUI/Model
    ${SNAP_SOURCE_DIR}/GUI/Renderer
    ${SNAP_SOURCE_DIR}/GUI/Renderer/OrientationWidget/Reorient
    ${SNAP_SOURCE_DIR}/GUI/Qt
    ${SNAP_SOURCE_DIR}/GUI/Qt/Components
    ${SNAP_SOURCE_DIR}/GUI/Qt/Coupling
    ${SNAP_SOURCE_DIR}/GUI/Qt/External
    ${SNAP_SOURCE_DIR}/GUI/Qt/External/ColorWheel
    ${SNAP_SOURCE_DIR}/GUI/Qt/ModelView
    ${SNAP_SOURCE_DIR}/GUI/Qt/Testing
    ${SNAP_SOURCE_DIR}/GUI/Qt/View
    ${SNAP_SOURCE_DIR}/GUI/Qt/Windows
    ${SNAP_SOURCE_DIR}/GUI/Qt/Windows/DSS
    ${SNAP_SOURCE_DIR}/GUI/Qt/Windows/MeshExportWizard
    ${SNAP_SOURCE_DIR}/GUI/Qt/Windows/MeshImportWizard
    ${SNAP_SOURCE_DIR}/GUI/Qt/Windows/Registration
    ${SNAP_SOURCE_DIR}/Testing/Logic
    ${SNAP_SOURCE_DIR}/Testing/GUI/Qt
    ${SNAP_SOURCE_DIR}/Testing/GUI/Qt/SSHTunnelTest
    ${SNAP_SYSTEM_INCLUDE_DIRS}
  )

ENDIF( CMAKE_GENERATOR MATCHES "Visual Studio 6" )

#--------------------------------------------------------------------------------
# Compiler-specific warinings
#--------------------------------------------------------------------------------

# Get rid of this ridiculous warning in VS8+
IF( MSVC )
  ADD_DEFINITIONS(-D_CRT_SECURE_NO_DEPRECATE)
  ADD_DEFINITIONS(-D_SCL_SECURE_NO_WARNINGS)
  ADD_DEFINITIONS(-D_CRT_SECURE_NO_WARNINGS)
  add_compile_options(/MP)
ENDIF( MSVC )
  
# Keep windows.h (pulled in e.g. by libssh via winsock2.h) from defining min
# and max macros, which break std::min/max and VNL. Needed for all Windows
# generators, including Ninja (used in CI), not just Visual Studio/NMake
IF( WIN32 )
  ADD_DEFINITIONS(-DNOMINMAX)
ENDIF( WIN32 )

#--------------------------------------------------------------------------------
# Define External Libraries
#--------------------------------------------------------------------------------

# ITK Libraries
SET(SNAP_ITK_LIBS ${ITK_LIBRARIES})

# VTK libs without QT
SET(SNAP_VTK_NONQT_LIBS
  VTK::ChartsCore
  VTK::CommonComputationalGeometry
  VTK::CommonCore
  VTK::CommonDataModel
  VTK::CommonExecutionModel
  VTK::CommonMath
  VTK::CommonTransforms
  VTK::FiltersCore
  VTK::FiltersGeneral
  VTK::FiltersGeometry
  VTK::FiltersSources
  VTK::IOExport
  VTK::IOGeometry
  VTK::IOImage
  VTK::IOLegacy
  VTK::IOPLY
  VTK::ImagingCore
  VTK::ImagingGeneral
  VTK::InteractionStyle
  VTK::InteractionWidgets
  VTK::RenderingAnnotation
  VTK::RenderingContextOpenGL2
  VTK::RenderingCore
  VTK::RenderingExternal
  VTK::RenderingLOD
  VTK::RenderingOpenGL2
  VTK::RenderingUI
  VTK::RenderingVolume
  VTK::RenderingVolumeOpenGL2
  VTK::RenderingGL2PSOpenGL2
  VTK::ViewsContext2D
)

# Core VTK libraries
SET(SNAP_VTK_LIBS ${SNAP_VTK_NONQT_LIBS} VTK::GUISupportQt)

# Libraries provided by the submodules
SET(SNAP_SUBMODULE_LIBS
  cnd_api
  cnd_driver
  cnd_maxflow
  greedyapi)

# System libraries
SET(SNAP_SYSTEM_LIBS
  ${CURL_LIBRARIES}
  ssh
  ${SYSTEM_LIBS}
)

# Designate the external libraries used by SNAP
SET(SNAP_EXTERNAL_LIBS 
  ${SNAP_SUBMODULE_LIBS}
  ${SNAP_ITK_LIBS} 
  ${SNAP_VTK_LIBS} 
  ${SNAP_SYSTEM_LIBS}
)

# Non-graphical external libs (a subset)
SET(SNAP_EXTERNAL_LIBS_LITE
  ${SNAP_SUBMODULE_LIBS}
  ${SNAP_ITK_LIBS}
  ${SNAP_VTK_NONQT_LIBS}
  ${SNAP_SYSTEM_LIBS}
)

#--------------------------------------------------------------------------------
# Include C3D Library as submodule
#--------------------------------------------------------------------------------
SET(CONVERT3D_SOURCE_DIR ${SNAP_SOURCE_DIR}/Submodules/c3d)
SET(CONVERT3D_BINARY_DIR ${SNAP_BINARY_DIR}/Submodules/c3d)
SET(CONVERT3D_BUILD_AS_SUBPROJECT ON)
SET(CONVERT3D_SUBPROJECT_BUILD_CLI_TOOLS ON)
SET(CONVERT3D_SUBPROJECT_INSTALL_CLI_TOOLS ON)
SET(CONVERT3D_SUBPROJECT_CLI_INSTALL_PATH ${SNAP_CLI_INSTALL_PATH})
ADD_SUBDIRECTORY(${CONVERT3D_SOURCE_DIR})

#--------------------------------------------------------------------------------
# Include Greedy Library as submodule
#--------------------------------------------------------------------------------
SET(GREEDY_SOURCE_DIR ${SNAP_SOURCE_DIR}/Submodules/greedy)
SET(GREEDY_BINARY_DIR ${SNAP_BINARY_DIR}/Submodules/greedy)
SET(GREEDY_BUILD_AS_SUBPROJECT ON)
SET(GREEDY_SUBPROJECT_BUILD_CLI ON)
SET(GREEDY_SUBPROJECT_INSTALL_CLI ON)
SET(GREEDY_SUBPROJECT_CLI_INSTALL_PATH ${SNAP_CLI_INSTALL_PATH})
ADD_SUBDIRECTORY(${GREEDY_SOURCE_DIR})


#--------------------------------------------------------------------------------
# Define SNAP library targets (logic and UI)
#--------------------------------------------------------------------------------

# Wrap the QT input files
QT6_WRAP_UI(UI_FORM_HEADERS ${UI_FORMS})
QT6_WRAP_CPP(UI_WRAPPED_MOC_HEADERS ${UI_MOC_HEADERS})
QT6_ADD_RESOURCES(UI_RESOURCES_RCC ${UI_RESOURCES})

# The SNAP logic library
ADD_LIBRARY(itksnaplogic ${LOGIC_CXX} ${LOGIC_HEADERS})

# The UI model library
ADD_LIBRARY(itksnapui_model ${UI_GENERIC_CXX} ${UI_GENERIC_HEADERS})

# The user interface code library
ADD_LIBRARY(itksnapui_qt
  ${UI_QT_CXX} ${UI_WRAPPED_MOC_HEADERS} ${UI_MOC_HEADERS} 
  ${UI_NONMOC_HEADERS} ${UI_FORM_HEADERS} ${UI_RESOURCES_RCC})

# This is experimental: it seems that shared libraries do not
# build accurately (at least on MacOS) without the following
# two lines
TARGET_LINK_LIBRARIES(itksnaplogic ${SNAP_EXTERNAL_LIBS_LITE})
TARGET_LINK_LIBRARIES(itksnapui_model itksnaplogic ${SNAP_EXTERNAL_LIBS})
TARGET_LINK_LIBRARIES(itksnapui_qt itksnapui_model ${SNAP_QT_LIBRARIES} ${SNAP_EXTERNAL_LIBS})

# Designate the SNAP internal libraries
SET(SNAP_INTERNAL_LIBS itksnapui_qt itksnapui_model itksnaplogic)

# Set up include directories for these targets
FOREACH(target ${SNAP_INTERNAL_LIBS})
  TARGET_INCLUDE_DIRECTORIES(${target} PUBLIC ${SNAP_INCLUDE_DIRS})

  # VTK autoinit mechanism
  vtk_module_autoinit(TARGETS ${target} MODULES ${VTK_LIBRARIES})
ENDFOREACH()

#--------------------------------------------------------------------------------
# Define main SNAP executable
#--------------------------------------------------------------------------------

# Code for the main application
SET(SNAP_MAIN_SRC GUI/Qt/main.cxx)

# On Apple, configure the application icon
IF(APPLE)

  # the icon file
  SET(SNAP_OSX_ICON ${SNAP_SOURCE_DIR}/Utilities/MacOS/BundleResources/itksnap.icns)

  # include the icns file in the target
  SET(SNAP_MAIN_SRC ${SNAP_MAIN_SRC} ${SNAP_OSX_ICON})

ENDIF(APPLE)

# On Windows, add the .RC file to the sources
IF(WIN32)

  # Add the .rc file
  SET(SNAP_MAIN_SRC ${SNAP_MAIN_SRC} ${SNAP_SOURCE_DIR}/Utilities/Win32/itksnap.rc)

  # Application manifest, which requests the UTF-8 process code page so that non-ASCII paths
  # in argv and in narrow Win32 API calls are decoded as UTF-8. MSVC passes .manifest sources
  # to the linker.
  IF(MSVC)
    SET(SNAP_WIN32_MANIFEST ${SNAP_SOURCE_DIR}/Utilities/Win32/itksnap.manifest)
    SET(SNAP_MAIN_SRC ${SNAP_MAIN_SRC} ${SNAP_WIN32_MANIFEST})
  ENDIF(MSVC)

ENDIF(WIN32)

# On Windows, embed a VERSIONINFO resource so that the version and publisher
# can be read from the executable (Explorer, deployment tools)
FUNCTION(snap_add_version_resource target description)
  IF(WIN32)
    SET(SNAP_RC_TARGET ${target})
    SET(SNAP_RC_DESCRIPTION ${description})
    STRING(SUBSTRING ${SNAP_VERSION_RELEASE_DATE} 0 4 SNAP_RC_YEAR)
    SET(rc_file ${SNAP_BINARY_DIR}/Win32/${target}_version.rc)
    CONFIGURE_FILE(${SNAP_SOURCE_DIR}/Utilities/Win32/version.rc.in ${rc_file} @ONLY)
    TARGET_SOURCES(${target} PRIVATE ${rc_file})
  ENDIF(WIN32)
ENDFUNCTION()


# Define the main SNAP executable
SET(SNAP_BUNDLE_NAME ITK-SNAP)

# Configure the executable's sources and libraries
qt_add_executable(${SNAP_BUNDLE_NAME} WIN32 ${SNAP_MAIN_SRC})
TARGET_LINK_LIBRARIES(${SNAP_BUNDLE_NAME} PRIVATE ${SNAP_INTERNAL_LIBS} ${SNAP_EXTERNAL_LIBS})
TARGET_INCLUDE_DIRECTORIES(${SNAP_BUNDLE_NAME} PUBLIC ${SNAP_INCLUDE_DIRS})
set_target_properties(${SNAP_BUNDLE_NAME} PROPERTIES INSTALL_RPATH_USE_LINK_PATH TRUE)
snap_add_version_resource(${SNAP_BUNDLE_NAME} "ITK-SNAP")

# ITK-SNAP has no QML files: Qt6::Qml is only used for QJSEngine in the GUI test
# engine. Without this, Qt runs qmlimportscanner over the whole source tree at the
# end of every configure, including a build directory placed inside it. In CI,
# after cpack, that took several minutes per configure on macOS.
set_target_properties(${SNAP_BUNDLE_NAME} PROPERTIES QT_QML_MODULE_NO_IMPORT_SCAN TRUE)

#--------------------------------------------------------------------------------
# QT Internationalization
#--------------------------------------------------------------------------------

set(QT_I18N_TRANSLATED_LANGUAGES de es zh_CN ja fr pt_BR)
string(JOIN " " QT_I18N_TRANSLATED_LANGUAGES_STRING ${QT_I18N_TRANSLATED_LANGUAGES})
# The Logic and Model libraries, which cannot use Qt, are scanned for strings
# marked with SNAP_TRANSLATE_NOOP (progress task titles) or passed to
# SNAPTranslate (default layer nicknames)
qt_add_translations(
  TARGETS ${SNAP_BUNDLE_NAME}
  SOURCE_TARGETS itksnapui_qt itksnapui_model itksnaplogic ${SNAP_BUNDLE_NAME}
  TS_FILE_DIR GUI/Qt/Translations
  TS_FILE_BASE itksnap
  LUPDATE_OPTIONS
    -tr-function-alias QT_TRANSLATE_NOOP+=SNAP_TRANSLATE_NOOP,translate+=SNAPTranslate
)

# Machine translation of the strings that are new or have changed. The target
# auto_translate brings the .ts files up to date with the code (this is what
# update_translations does) and then has an OpenAI model translate the strings
# that are left unfinished. It changes the .ts files in the source tree, costs
# money and needs an API key, so it is only run by hand:
#
#   cmake --build <build> --target auto_translate
#
# The Python it runs must have the openai and pydantic packages
find_package(Python3 COMPONENTS Interpreter QUIET)
set(SNAP_TRANSLATION_PYTHON "${Python3_EXECUTABLE}" CACHE FILEPATH
  "Python interpreter with the openai package, used by the auto_translate target")
set(SNAP_TRANSLATION_API_KEY_FILE "" CACHE FILEPATH
  "File with the OpenAI API key for the auto_translate target (if empty, OPENAI_API_KEY is used)")
mark_as_advanced(SNAP_TRANSLATION_PYTHON SNAP_TRANSLATION_API_KEY_FILE)
if(SNAP_TRANSLATION_PYTHON)
  set(_translate_args
    --rootdir ${SNAP_SOURCE_DIR}
    --locales ${QT_I18N_TRANSLATED_LANGUAGES})
  if(SNAP_TRANSLATION_API_KEY_FILE)
    list(APPEND _translate_args --api-key-file ${SNAP_TRANSLATION_API_KEY_FILE})
  endif()
  add_custom_target(auto_translate
    COMMAND ${SNAP_TRANSLATION_PYTHON}
      ${SNAP_SOURCE_DIR}/Utilities/Translation/translate_itksnap.py ${_translate_args}
    COMMENT "Translating unfinished strings in the .ts files"
    USES_TERMINAL VERBATIM)
  add_dependencies(auto_translate update_translations)
endif()

#--------------------------------------------------------------------------------
# Testing-related executables
#--------------------------------------------------------------------------------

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
  SnakeROIPanel
  ReloadSegmentation
  AdaptiveBrush
  RegistrationReslice
  Large2DImages
)

SET(TESTDATA_DIR "${SNAP_SOURCE_DIR}/Testing/TestData")
set(TEMP ${SNAP_BINARY_DIR}/Testing/Temporary)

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

ADD_EXECUTABLE(remote_image_load_test
    Testing/Logic/RemoteImageLoadTest.cxx)
TARGET_LINK_LIBRARIES(remote_image_load_test ${SNAP_EXTERNAL_LIBS} itksnaplogic)
TARGET_INCLUDE_DIRECTORIES(remote_image_load_test PUBLIC ${SNAP_INCLUDE_DIRS})

# Base URL for GitHub raw content used by the remote tests below.
set(GITHUB_TESTDATA_URL
  "itksnap-https://raw.githubusercontent.com/pyushkevich/itksnap/refs/heads/master/Testing/TestData")

# Test: load a single image over HTTPS and compare against the local copy.
add_test(NAME RemoteImageLoadTest_SingleImage
  COMMAND remote_image_load_test
    --regression-test -g
    "${GITHUB_TESTDATA_URL}/MRIcrop-orig.gipl.gz"
    "${TESTDATA_DIR}/MRIcrop-orig.gipl.gz")

# Test: a percent-encoded URL (here the "." of the extension, %2E). The URL
# must not be used as a printf format (where %2E is a conversion), and the
# downloaded file must get the decoded name so the format is detected.
add_test(NAME RemoteImageLoadTest_EncodedURL
  COMMAND remote_image_load_test
    --regression-test -g
    "${GITHUB_TESTDATA_URL}/MRIcrop-orig.gipl%2Egz"
    "${TESTDATA_DIR}/MRIcrop-orig.gipl.gz")

# Test: load a workspace that includes a standalone mesh layer over HTTPS
# and verify both the image layers and the mesh layer count match local.
add_test(NAME RemoteImageLoadTest_WorkspaceWithMesh
  COMMAND remote_image_load_test
    --regression-test -w
    "${GITHUB_TESTDATA_URL}/MRIcrop-with-mesh.itksnap"
    "${TESTDATA_DIR}/MRIcrop-with-mesh.itksnap")

# Test: cache behaviour — clear the cache, download a file, verify the cache
# is populated with ETag/Last-Modified tokens, download again, and confirm
# the file was not re-written (304 conditional-GET hit).
add_test(NAME RemoteImageLoadTest_Cache
  COMMAND remote_image_load_test
    --test-cache
    "${GITHUB_TESTDATA_URL}/MRIcrop-orig.gipl.gz")

# Test: the history and the per-image settings of an image loaded from a URL
# use the URL, so the settings come back when it is opened again.
add_test(NAME RemoteImageLoadTest_URLKeys
  COMMAND remote_image_load_test
    --test-url-keys
    "${GITHUB_TESTDATA_URL}/MRIcrop-orig.gipl.gz?x=1")

# Test: save a workspace containing a layer loaded from a URL, check that the
# URL is stored as-is, and reopen it.
add_test(NAME RemoteImageLoadTest_SaveWorkspace
  COMMAND remote_image_load_test
    --test-save-workspace
    "${GITHUB_TESTDATA_URL}/MRIcrop-orig.gipl.gz"
    ${TEMP})

# Test: cancelling an HTTP download from the progress callback stops it
add_test(NAME RemoteImageLoadTest_Cancel
  COMMAND remote_image_load_test
    --test-cancel
    "${GITHUB_TESTDATA_URL}/MRIcrop-orig.gipl.gz")

set(SNAP_REMOTE_TESTS
  RemoteImageLoadTest_SingleImage
  RemoteImageLoadTest_EncodedURL
  RemoteImageLoadTest_WorkspaceWithMesh
  RemoteImageLoadTest_Cache
  RemoteImageLoadTest_SaveWorkspace
  RemoteImageLoadTest_Cancel
  RemoteImageLoadTest_URLKeys)

# Remote tests require network access; tag them so CI can skip them easily.
set_tests_properties(${SNAP_REMOTE_TESTS} PROPERTIES
  LABELS "Remote"
  TIMEOUT 120)

# Each remote test gets an application data directory of its own, away from
# the user's profile and from the other remote tests running in parallel: they
# all write to the download cache, and some clear it or write settings. The
# directory comes from APPDATA on Windows and HOME on Linux; on macOS the
# test's delegate puts it in the working directory.
foreach(_test ${SNAP_REMOTE_TESTS})
  set(_home "${CMAKE_CURRENT_BINARY_DIR}/Testing/${_test}_Home")
  file(MAKE_DIRECTORY ${_home})
  IF(WIN32)
    set_tests_properties(${_test} PROPERTIES ENVIRONMENT "APPDATA=${_home}")
  ELSEIF(APPLE)
    set_tests_properties(${_test} PROPERTIES WORKING_DIRECTORY "${_home}")
  ELSE()
    set_tests_properties(${_test} PROPERTIES ENVIRONMENT "HOME=${_home}")
  ENDIF()
endforeach()

# Test: offline check of the fw:// URL grammar. No network, no API key. HOME
# is pointed at an empty directory so a developer's ~/.fw/config.yml is not
# read and valid forms stop at the absent key prompt. The key lookup reads HOME
# before USERPROFILE on Windows too, so this works on every platform. No Remote
# label since it runs offline.
add_test(NAME RemoteImageLoadTest_FlywheelURLForms
  COMMAND remote_image_load_test --test-fw-url-forms)
set(FW_URLFORMS_HOME "${CMAKE_CURRENT_BINARY_DIR}/Testing/FlywheelURLFormsHome")
file(MAKE_DIRECTORY ${FW_URLFORMS_HOME})
set_tests_properties(RemoteImageLoadTest_FlywheelURLForms PROPERTIES
  ENVIRONMENT "HOME=${FW_URLFORMS_HOME}"
  TIMEOUT 60)

# Tests against remote_test_server.py, which serves the test data over SFTP,
# HTTP and a mock Flywheel API on local ports while it runs the test command.
# They need no internet, so they are not labelled "Remote". They are only added
# when the Python module asyncssh is installed (checked at every configure, so
# installing it and re-running CMake adds them). If asyncssh goes missing later,
# the server exits with 77 and the test is reported as skipped.
# Each test passes a first port; the servers use it and the next two ports.
FIND_PACKAGE(Python3 COMPONENTS Interpreter QUIET)
SET(SNAP_REMOTE_SERVER_TESTS OFF)
IF(Python3_Interpreter_FOUND)
  EXECUTE_PROCESS(COMMAND ${Python3_EXECUTABLE} -c "import asyncssh"
    RESULT_VARIABLE _asyncssh_rc OUTPUT_QUIET ERROR_QUIET)
  IF(_asyncssh_rc EQUAL 0)
    SET(SNAP_REMOTE_SERVER_TESTS ON)
  ELSE()
    MESSAGE(STATUS "Python module asyncssh not found for ${Python3_EXECUTABLE}: "
                   "the remote server tests are not added")
  ENDIF()
ENDIF()
IF(SNAP_REMOTE_SERVER_TESTS)
  function(add_remote_server_test name first_port)
    math(EXPR _http_port "${first_port} + 1")
    math(EXPR _fw_port "${first_port} + 2")
    set(_root "${CMAKE_CURRENT_BINARY_DIR}/Testing/${name}_Server")
    add_test(NAME ${name}
      COMMAND ${Python3_EXECUTABLE}
        ${SNAP_SOURCE_DIR}/Testing/RemoteServer/remote_test_server.py
        --root ${_root} --data ${TESTDATA_DIR}
        --sftp-port ${first_port} --http-port ${_http_port} --fw-port ${_fw_port}
        ${ARGN})
    # The application data directory of the test is the working directory on
    # macOS (see the SNAP_REMOTE_TESTS loop above) and HOME elsewhere, which
    # the server sets
    set(_work "${CMAKE_CURRENT_BINARY_DIR}/Testing/${name}_Work")
    file(MAKE_DIRECTORY ${_work})
    set_tests_properties(${name} PROPERTIES
      WORKING_DIRECTORY ${_work}
      SKIP_RETURN_CODE 77
      TIMEOUT 120)
    IF(WIN32)
      set_tests_properties(${name} PROPERTIES ENVIRONMENT "APPDATA=${_work}")
    ENDIF()
  endfunction()

  # The servers themselves, checked with Python clients
  add_remote_server_test(RemoteServerSelfTest 8940 --self-test)

  # Downloads from the test server with key login and a known host key
  add_remote_server_test(RemoteImageLoadTest_SFTPServer 8943
    -- $<TARGET_FILE:remote_image_load_test>
       --regression-test -g "sftp://testuser@127.0.0.1:8943/MRIcrop-orig.gipl.gz"
       "${TESTDATA_DIR}/MRIcrop-orig.gipl.gz")

  # Saving images to a URL: the server's copy, reopening it, replacing it (the
  # cached copy must go), and a failed upload
  foreach(_case "SFTP;8946;sftp;uploaded.nii.gz"
                "SCP;8949;scp;uploaded_scp.nii.gz")
    list(GET _case 0 _name)
    list(GET _case 1 _port)
    list(GET _case 2 _scheme)
    list(GET _case 3 _file)
    add_remote_server_test(RemoteSaveTest_${_name} ${_port}
      -- $<TARGET_FILE:remote_image_load_test>
         --test-upload "${_scheme}://testuser@127.0.0.1:${_port}/${_file}"
         "${TESTDATA_DIR}/MRIcrop-orig.gipl.gz" "${TESTDATA_DIR}/MRIcrop-seg.gipl.gz"
         "${CMAKE_CURRENT_BINARY_DIR}/Testing/RemoteSaveTest_${_name}_Server/sftp/${_file}")
  endforeach()

  # A format that writes two files: both must be uploaded
  set(_srv "${CMAKE_CURRENT_BINARY_DIR}/Testing/RemoteSaveTest_MHD_Server/sftp")
  add_remote_server_test(RemoteSaveTest_MHD 8952
    -- $<TARGET_FILE:remote_image_load_test>
       --test-upload-multifile "sftp://testuser@127.0.0.1:8952/uploaded.mhd"
       "${TESTDATA_DIR}/MRIcrop-orig.gipl.gz" "${_srv}/uploaded.mhd" "${_srv}/uploaded.raw")

  # A cancelled upload leaves the file on the server as it was
  add_remote_server_test(RemoteSaveTest_Cancel 8955
    -- $<TARGET_FILE:remote_image_load_test>
       --test-upload-cancel "sftp://testuser@127.0.0.1:8955/MRIcrop-seg.gipl.gz"
       "${TESTDATA_DIR}/MRIcrop-orig.gipl.gz"
       "${CMAKE_CURRENT_BINARY_DIR}/Testing/RemoteSaveTest_Cancel_Server/sftp/MRIcrop-seg.gipl.gz"
       "${TESTDATA_DIR}/MRIcrop-seg.gipl.gz")

  # Saving to the mock Flywheel server, with a direct URL and a find/ URL
  # (resolved by label to the acquisition a0001). The key in the client's
  # config has the host with its port, "127.0.0.1:<port>:<secret>".
  set(_fw_find "find/testgroup/TestProject/sub-01/ses-01/acquisitions/T1w")
  set(_fw_find_analysis "find/testgroup/TestProject/sub-01/ses-01/analyses/seg")
  foreach(_case "FlywheelDirect;8958;acquisitions/a0001;uploaded.nii.gz"
                "FlywheelFind;8961;${_fw_find};uploaded_find.nii.gz")
    list(GET _case 0 _name)
    list(GET _case 1 _port)
    list(GET _case 2 _container)
    list(GET _case 3 _file)
    math(EXPR _fw_port "${_port} + 2")
    add_remote_server_test(RemoteSaveTest_${_name} ${_port}
      -- $<TARGET_FILE:remote_image_load_test>
         --test-upload "fw://127.0.0.1:${_fw_port}/${_container}/files/${_file}"
         "${TESTDATA_DIR}/MRIcrop-orig.gipl.gz" "${TESTDATA_DIR}/MRIcrop-seg.gipl.gz"
         "${CMAKE_CURRENT_BINARY_DIR}/Testing/RemoteSaveTest_${_name}_Server/fw/acquisitions/a0001/${_file}")
  endforeach()

  # A wrong Flywheel API key is reported, not ignored
  add_remote_server_test(RemoteSaveTest_FlywheelBadKey 8964 --fw-config-key wrongkey
    -- $<TARGET_FILE:remote_image_load_test>
       --test-upload-refused "fw://127.0.0.1:8966/acquisitions/a0001/files/uploaded.nii.gz"
       "${TESTDATA_DIR}/MRIcrop-orig.gipl.gz")

  # A cancelled Flywheel upload leaves the file as it was
  add_remote_server_test(RemoteSaveTest_FlywheelCancel 8967
    -- $<TARGET_FILE:remote_image_load_test>
       --test-upload-cancel "fw://127.0.0.1:8969/acquisitions/a0001/files/MRIcrop-seg.gipl.gz"
       "${TESTDATA_DIR}/MRIcrop-orig.gipl.gz"
       "${CMAKE_CURRENT_BINARY_DIR}/Testing/RemoteSaveTest_FlywheelCancel_Server/fw/acquisitions/a0001/MRIcrop-seg.gipl.gz"
       "${TESTDATA_DIR}/MRIcrop-seg.gipl.gz")

  # Downloads from the mock Flywheel server, by ID and by label
  foreach(_case "Direct;8970;acquisitions/a0001" "Find;8973;${_fw_find}")
    list(GET _case 0 _name)
    list(GET _case 1 _port)
    list(GET _case 2 _container)
    math(EXPR _fw_port "${_port} + 2")
    add_remote_server_test(RemoteImageLoadTest_Flywheel${_name} ${_port}
      -- $<TARGET_FILE:remote_image_load_test>
         --regression-test -g "fw://127.0.0.1:${_fw_port}/${_container}/files/MRIcrop-orig.gipl.gz"
         "${TESTDATA_DIR}/MRIcrop-orig.gipl.gz")
  endforeach()

  # Saving a workspace opened from the server back to it, and under another
  # name next to it
  set(_ws MRIcrop-with-mesh.itksnap)
  add_remote_server_test(RemoteSaveTest_WorkspaceSFTP 8985
    -- $<TARGET_FILE:remote_image_load_test>
       --test-workspace-upload "sftp://testuser@127.0.0.1:8985/${_ws}"
       "${CMAKE_CURRENT_BINARY_DIR}/Testing/RemoteSaveTest_WorkspaceSFTP_Server/sftp/${_ws}"
       "${TESTDATA_DIR}/MRIcrop-seg.gipl.gz")
  foreach(_case "Direct;8988;acquisitions/a0001" "Find;8991;${_fw_find}")
    list(GET _case 0 _name)
    list(GET _case 1 _port)
    list(GET _case 2 _container)
    math(EXPR _fw_port "${_port} + 2")
    add_remote_server_test(RemoteSaveTest_WorkspaceFlywheel${_name} ${_port}
      -- $<TARGET_FILE:remote_image_load_test>
         --test-workspace-upload "fw://127.0.0.1:${_fw_port}/${_container}/files/${_ws}"
         "${CMAKE_CURRENT_BINARY_DIR}/Testing/RemoteSaveTest_WorkspaceFlywheel${_name}_Server/fw/acquisitions/a0001/${_ws}"
         "${TESTDATA_DIR}/MRIcrop-seg.gipl.gz")
  endforeach()

  # Flywheel analyses: files in them are saved to the analysis's session by
  # default; an analysis made by a gear refuses uploads (422) and one made by
  # hand refuses to replace a file (409)
  set(_fw "fw://127.0.0.1:8999")
  set(_seg MRIcrop-seg.gipl.gz)
  add_remote_server_test(RemoteSaveTest_FlywheelAnalysisURL 8997
    -- $<TARGET_FILE:remote_image_load_test> --test-save-url
       "${_fw}/analyses/n0001/files/${_seg}" "${_fw}/sessions/e0001/files/${_seg}"
       "${_fw}/${_fw_find_analysis}/files/${_seg}" "${_fw}/sessions/e0001/files/${_seg}"
       "${_fw}/acquisitions/a0001/files/${_seg}" "${_fw}/acquisitions/a0001/files/${_seg}"
       "sftp://testuser@127.0.0.1:8997/${_seg}" "sftp://testuser@127.0.0.1:8997/${_seg}"
       "http://127.0.0.1:8998/${_seg}" "http://127.0.0.1:8998/${_seg}")
  add_remote_server_test(RemoteSaveTest_FlywheelAnalysisGear 9000
    -- $<TARGET_FILE:remote_image_load_test> --test-upload-refused
       "fw://127.0.0.1:9002/analyses/n0001/files/new.nii.gz"
       "${TESTDATA_DIR}/MRIcrop-orig.gipl.gz" "HTTP 422")
  add_remote_server_test(RemoteSaveTest_FlywheelAnalysisRepeat 9003
    -- $<TARGET_FILE:remote_image_load_test> --test-upload-refused
       "fw://127.0.0.1:9005/analyses/n0002/files/MRIcrop-orig.gipl.gz"
       "${TESTDATA_DIR}/MRIcrop-orig.gipl.gz" "HTTP 409")
ENDIF()

# Saving to an http(s) URL is refused before any connection is made
add_test(NAME RemoteSaveTest_HTTPRefused
  COMMAND remote_image_load_test
    --test-upload-refused "https://127.0.0.1:1/uploaded.nii.gz"
    "${TESTDATA_DIR}/MRIcrop-orig.gipl.gz")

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

# On Windows, let every test find the Qt and VTK DLLs by prepending their
# directories to the inherited PATH (this must follow all ADD_TEST calls)
IF(WIN32 AND NOT CMAKE_VERSION VERSION_LESS 3.22)
  FILE(TO_NATIVE_PATH ${QT_BINARY_DIR} QT_BINARY_DIR_NATIVE)
  GET_PROPERTY(SNAP_ALL_TESTS DIRECTORY PROPERTY TESTS)
  SET_PROPERTY(TEST ${SNAP_ALL_TESTS} APPEND PROPERTY ENVIRONMENT_MODIFICATION
    "PATH=path_list_prepend:${QT_BINARY_DIR_NATIVE}"
    "PATH=path_list_prepend:$<TARGET_FILE_DIR:VTK::CommonCore>")
ENDIF()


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


INCLUDE(CTest)

#--------------------------------------------------------------------------------
# Copy and configure the program data directory
#--------------------------------------------------------------------------------

# All program files - use recursive globbing. The patterns must include the
# ProgramData directory; on their own they match the whole source tree,
# including a build directory placed inside it.
SET(SNAP_PROGRAM_DATA_DIR ${SNAP_SOURCE_DIR}/ProgramData)
FILE(GLOB_RECURSE SNAP_PROGRAM_DATA_FILES
  ${SNAP_PROGRAM_DATA_DIR}/*.txt ${SNAP_PROGRAM_DATA_DIR}/*.html
  ${SNAP_PROGRAM_DATA_DIR}/*.gif ${SNAP_PROGRAM_DATA_DIR}/*.png
  ${SNAP_PROGRAM_DATA_DIR}/*.img.gz ${SNAP_PROGRAM_DATA_DIR}/*.hdr)

# Copy documentation from the source tree to the build tree
FOREACH(DATAFILE ${SNAP_PROGRAM_DATA_FILES})
  FILE(RELATIVE_PATH SHORTNAME ${SNAP_SOURCE_DIR} ${DATAFILE})
  CONFIGURE_FILE(
    ${SNAP_SOURCE_DIR}/${SHORTNAME}
    ${SNAP_BINARY_DIR}/${SHORTNAME}
   COPYONLY)
ENDFOREACH(DATAFILE)

#--------------------------------------------------------------------------------
# Workspace tool (itksnap-wt). This is added before the packaging section so that
# it is installed before the Qt deployment script runs (see below).
#--------------------------------------------------------------------------------
ADD_SUBDIRECTORY(${SNAP_SOURCE_DIR}/Utilities/Workspace)

#--------------------------------------------------------------------------------
# INSTALLATION AND PACKAGING SECTION
#--------------------------------------------------------------------------------

MESSAGE(STATUS "=== Installation Section ===")
MESSAGE(STATUS "   CMAKE_SYSTEM_PROCESSOR ${CMAKE_SYSTEM_PROCESSOR}")
MESSAGE(STATUS "   CMAKE_SYSTEM_NAME ${CMAKE_SYSTEM_NAME}")

#--------------------------------------------------------------------------------
# Install the application

IF(APPLE)

  # Use the Bundle insaller
  SET(CPACK_GENERATOR Bundle)
  SET(CPACK_EXTENSION "dmg")

  # Set the name of the application
  SET(CPACK_BUNDLE_NAME "ITK-SNAP")

  # Set the info.plist file
  SET(CPACK_BUNDLE_PLIST_SOURCE ${SNAP_SOURCE_DIR}/Utilities/MacOS/BundleResources/Info.plist)
  SET(CPACK_BUNDLE_PLIST "${CMAKE_CURRENT_BINARY_DIR}/Info.plist")
  CONFIGURE_FILE("${CPACK_BUNDLE_PLIST_SOURCE}" "${CPACK_BUNDLE_PLIST}" @ONLY)
  INSTALL(FILES ${CPACK_BUNDLE_PLIST} DESTINATION ..)

  # The icon
  SET(CPACK_BUNDLE_ICON ${SNAP_SOURCE_DIR}/Utilities/MacOS/BundleResources/itksnap.icns)
  SET(CPACK_PACKAGE_ICON ${SNAP_SOURCE_DIR}/Utilities/MacOS/BundleResources/itksnap.icns)

  # The keychain used to store codesigning certificate and the notary tool password
  SET(SNAP_MACOS_KEYCHAIN "" CACHE STRING "Keychain where the code signing certificate, notarize password are stored")
  SET(SNAP_MACOS_KEYCHAIN_PASSWORD_FILE "" CACHE STRING "File containing the password to unlock the keychain")
  MARK_AS_ADVANCED(SNAP_MACOS_KEYCHAIN)
  MARK_AS_ADVANCED(SNAP_MACOS_KEYCHAIN_PASSWORD_FILE)

  # Code signing certificate - optional
  # Make it possible to specify the certificate name in an environment variable
  # because they contain spaces and CMake can't handle the spaces in -D arguments
  SET(SNAP_MACOSX_CODESIGN_CERT "" CACHE STRING "Name of the Apple Developer Certificate to sign application")
  MARK_AS_ADVANCED(SNAP_MACOSX_CODESIGN_CERT)

  # Notarization keychain profile
  SET(SNAP_MACOS_NOTARYTOOL_PROFILE "" CACHE STRING "Notary tool password name, see https://developer.apple.com/documentation/security/notarizing_macos_software_before_distribution/customizing_the_notarization_workflow")
  # SET(SNAP_MACOS_NOTARYTOOL_KEYCHAIN "default" CACHE STRING "Notary tool keychain, if not storing password in default keychain")
  MARK_AS_ADVANCED(SNAP_MACOS_NOTARYTOOL_PROFILE)
  # MARK_AS_ADVANCED(SNAP_MACOS_NOTARYTOOL_KEYCHAIN)

  # Create a script that can unlock the keychain
  CONFIGURE_FILE(${CMAKE_SOURCE_DIR}/Utilities/MacOS/unlock_keychain.cmake ${CMAKE_BINARY_DIR}/Utilities/MacOS/unlock_keychain.cmake @ONLY)

  # Make it possible to specify the certificate name in an environment variable
  # because they contain spaces and CMake can't handle the spaces in -D arguments
  IF(NOT SNAP_MACOSX_CODESIGN_CERT)
    IF(DEFINED ENV{ITKSNAP_MACOS_CODESIGN_CERTIFICATE})
      SET(SNAP_MACOSX_CODESIGN_CERT "$ENV{ITKSNAP_MACOS_CODESIGN_CERTIFICATE}")
      MESSAGE(STATUS "SNAP_MACOSX_CODESIGN_CERT set to '${SNAP_MACOSX_CODESIGN_CERT}' via environment")
    ENDIF()
  ENDIF()


  IF(SNAP_MACOSX_CODESIGN_CERT)
    SET(CPACK_BUNDLE_APPLE_CERT_APP ${SNAP_MACOSX_CODESIGN_CERT})
    SET(CPACK_BUNDLE_APPLE_ENTITLEMENTS ${SNAP_SOURCE_DIR}/Utilities/MacOS/BundleResources/entitlements.plist)
    SET(CPACK_PRE_BUILD_SCRIPTS ${CMAKE_BINARY_DIR}/Utilities/MacOS/unlock_keychain.cmake)

    # TODO: there has to be some way to determine all the executables that are included in
    # the package but I spent an hour trying and I give up. So here it is, hard-coded.
    SET(SNAP_MACOSX_CLI_EXES "c3d;c2d;c4d;c3d_affine_tool;greedy;greedy_template_average;itksnap-wt;itksnap;multi_chunk_greedy;greedy_propagation")
    FOREACH(exe ${SNAP_MACOSX_CLI_EXES})
      LIST(APPEND CPACK_BUNDLE_APPLE_CODESIGN_FILES "/Contents/bin/${exe}")
    ENDFOREACH()

    # ADD COMMANDS FOR NOTARIZATION
    IF(SNAP_MACOS_NOTARYTOOL_PROFILE)
      CONFIGURE_FILE(${CMAKE_SOURCE_DIR}/Utilities/MacOS/notarize_and_staple.cmake ${CMAKE_BINARY_DIR}/Utilities/MacOS/notarize_and_staple.cmake @ONLY)
      SET(CPACK_POST_BUILD_SCRIPTS ${CMAKE_BINARY_DIR}/Utilities/MacOS/notarize_and_staple.cmake)
    ENDIF()

    SET(CPACK_APPLE_BUNDLE_ID "itk-snap")
    SET(CPACK_BUNDLE_APPLE_CODESIGN_PARAMETER "-vv --deep -f --options=runtime")
  ENDIF()

  MESSAGE(STATUS "CPACK_BUNDLE_APPLE_CODESIGN_PARAMETER: ${CPACK_BUNDLE_APPLE_CODESIGN_PARAMETER}")

  # Install the main executable
  SNAP_INSTALL_GUI(${SNAP_BUNDLE_NAME} itksnap "--console")

  # Set the DS STORE speedup
  SET(SNAP_MACOSX_DSSTORE_SPEED_FACTOR 1.0 CACHE STRING "Speedup factor for Apple .DS_Store generator script")
  MARK_AS_ADVANCED(SNAP_MACOSX_DSSTORE_SPEED_FACTOR)

  CONFIGURE_FILE(${CMAKE_SOURCE_DIR}/Utilities/MacOS/BundleResources/make_dsstore.scpt ${CMAKE_BINARY_DIR}/Utilities/MacOS/BundleResources/make_dsstore.scpt)
  SET(CPACK_DMG_DS_STORE_SETUP_SCRIPT ${CMAKE_BINARY_DIR}/Utilities/MacOS/BundleResources/make_dsstore.scpt)
  SET(CPACK_DMG_BACKGROUND_IMAGE ${SNAP_SOURCE_DIR}/Utilities/MacOS/BundleResources/background.tiff)

  # Install the command-line installer
  INSTALL(FILES
    ${SNAP_SOURCE_DIR}/Utilities/MacOS/BundleResources/install_cmdl.sh
    DESTINATION ../bin COMPONENT Runtime
    PERMISSIONS OWNER_EXECUTE OWNER_WRITE OWNER_READ
    GROUP_EXECUTE GROUP_READ)

  # Use Qt deployment script to take care of plugins
  set(executable_path "../../../${SNAP_BUNDLE_NAME}.app")

  # Command-line tools in Contents/bin that link non-system libraries (libssh from
  # Homebrew). macdeployqt points them at the copies in Contents/Frameworks; otherwise
  # they would load the libraries from the build machine. Paths are relative to the
  # install prefix (Contents/Resources).
  set(deploy_cli_exes "../bin/itksnap-wt")

  qt_generate_deploy_script(
      TARGET ${SNAP_BUNDLE_NAME}
      OUTPUT_SCRIPT deploy_script
      CONTENT "
  qt_deploy_runtime_dependencies(
      EXECUTABLE \"${executable_path}\"
      ADDITIONAL_EXECUTABLES ${deploy_cli_exes}
      GENERATE_QT_CONF
  )
  qt_deploy_translations(
      CATALOGS qtbase
      LOCALES ${QT_I18N_TRANSLATED_LANGUAGES_STRING}
  )")
  install(SCRIPT ${deploy_script})

ELSEIF(WIN32)

  # Install to the bin directory
  INSTALL(TARGETS ${SNAP_BUNDLE_NAME} RUNTIME_DEPENDENCY_SET deps RUNTIME DESTINATION bin)

  # This code installs the .dll dependencies of ITK-SNAP that are not picked up by Qt
  # Thank you: https://discourse.cmake.org/t/install-runtime-dependency-set-appdeps-does-nothing-install/9741/17
  install(RUNTIME_DEPENDENCY_SET deps 
    PRE_EXCLUDE_REGEXES
      [=[api-ms-]=]
      [=[ext-ms-]=]
      [[kernel32\.dll]]
      [[libc\.so\..*]] [[libgcc_s\.so\..*]] [[libm\.so\..*]] [[libstdc\+\+\.so\..*]]
      [=[qt6]=]
    POST_EXCLUDE_REGEXES
      [=[.*system32\/.*\.dll]=]
      [=[^\/(lib|usr\/lib|usr\/local\/lib\/lib64)]=]
  )

  # Prepare a case-insensitive configuration check
  string(TOLOWER "${CMAKE_BUILD_TYPE}" config_lower)

  # On Windows, the libssh library does not seem to install automatically unless we manually
  # install it and its dependencies. This code finds the ssh.dll and libcrypto-3-x64.dll and
  # installs them in the bin directory
  #get_target_property(SSH_IMPORTED_LOCATION ssh LOCATION)
  #get_filename_component(SSH_DLL_PATH "${SSH_IMPORTED_LOCATION}" DIRECTORY)
  #MESSAGE(STATUS "SSH_DLL_PATH is ${SSH_DLL_PATH}")
  #find_file(SSH_DLL_FILE
  #  NAMES ssh.dll
  #  PATHS "${SSH_DLL_PATH}"
  #  NO_DEFAULT_PATH
  #)
  #find_file(SSH_LIBCRYPTO_FILE
  #  NAMES libcrypto-3-x64.dll
  #  PATHS "${SSH_DLL_PATH}"
  #  NO_DEFAULT_PATH
  #)
  #if(SSH_DLL_FILE AND SSH_LIBCRYPTO_FILE)
  #  message(STATUS "Installing LIBSSH DLL files: ${SSH_DLL_FILE} and ${SSH_LIBCRYPTO_FILE}")
  #  install(FILES "${SSH_DLL_FILE}" "${SSH_LIBCRYPTO_FILE}" DESTINATION bin)
  #else()
  #  message(WARNING "ssh.dll and/or libcrypto-3-x64.dll not found in ${SSH_DLL_PATH}")
  #endif()

  # Install with the plugin
  qt_generate_deploy_script(
      TARGET ${SNAP_BUNDLE_NAME}
      OUTPUT_SCRIPT deploy_script
      CONTENT "
  qt_deploy_runtime_dependencies(
      EXECUTABLE \"bin/${SNAP_BUNDLE_NAME}.exe\"
      GENERATE_QT_CONF
  )
  qt_deploy_translations(
      CATALOGS qtbase
      LOCALES ${QT_I18N_TRANSLATED_LANGUAGES_STRING}
  )")
  install(SCRIPT ${deploy_script})

  # On windows, we have to configure NSIS
  SET(CPACK_NSIS_MUI_ICON "${SNAP_SOURCE_DIR}/Utilities/Win32/snaplogo.ico")
  SET(CPACK_NSIS_INSTALLED_ICON_NAME "ITK-SNAP.exe")

  # Give it a windowsy directory name. This must be set before it is used for
  # the display name in Add/Remove Programs below
  SET(CPACK_PACKAGE_INSTALL_DIRECTORY "ITK-SNAP ${SNAP_VERSION_MAJOR}.${SNAP_VERSION_MINOR}")
  SET(CPACK_NSIS_DISPLAY_NAME "${CPACK_PACKAGE_INSTALL_DIRECTORY}")
  SET(CPACK_NSIS_HELP_LINK "http:\\\\\\\\www.itksnap.org")
  SET(CPACK_NSIS_URL_INFO_ABOUT "http:\\\\\\\\www.itksnap.org/credits.php")
  SET(CPACK_NSIS_MODIFY_PATH ON)
  SET(CPACK_NSIS_MENU_LINKS "http://itksnap.org" "ITK-SNAP Web Site")

  # CMake does not yet know to install into (x64) program files or not
  IF(CMAKE_CL_64)
    SET(CPACK_NSIS_INSTALL_ROOT "$PROGRAMFILES64")
  ENDIF(CMAKE_CL_64)

  # On Win32, the executable is the actual exe
  SET(CPACK_PACKAGE_EXECUTABLES ITK-SNAP "ITK-SNAP")

  # On Win32, we must include the redistributable
  IF(MSVC_VERSION GREATER 1399)

    # Determine which redistributable to use
    IF(CMAKE_SYSTEM_PROCESSOR STREQUAL "ARM64")
      SET(VCREDIST_SEARCH_NAME vc_redist.arm64.exe)
    ELSEIF(CMAKE_SYSTEM_PROCESSOR STREQUAL "x86")
      SET(VCREDIST_SEARCH_NAME vc_redist.x86.exe vcredist_x86.exe)
    ELSE(CMAKE_SYSTEM_PROCESSOR STREQUAL "ARM64")
      SET(VCREDIST_SEARCH_NAME vc_redist.x64.exe vcredist_x64.exe)
    ENDIF()

    FIND_PROGRAM(VCREDIST_EXE NAMES ${VCREDIST_SEARCH_NAME} PATHS $ENV{VCToolsRedistDir})
    IF(VCREDIST_EXE)
      MESSAGE(STATUS "Found MSVC redistributable ${VCREDIST_EXE}")
      GET_FILENAME_COMPONENT(VCREDIST_NAME ${VCREDIST_EXE} NAME)
      INSTALL(FILES ${VCREDIST_EXE} DESTINATION bin)
      SET(CPACK_NSIS_EXTRA_INSTALL_COMMANDS 
        "ExecWait '\\\"$INSTDIR\\\\bin\\\\${VCREDIST_NAME}\\\" /passive'")
    ENDIF(VCREDIST_EXE)
  ENDIF(MSVC_VERSION GREATER 1399)

  # Register itksnap-sftp://, itksnap-scp://, itksnap-https://, itksnap-http://, and itksnap-fw://
  # as URL scheme handlers so that tools and web pages can open remote files
  # directly in ITK-SNAP.
  foreach(_scheme itksnap-sftp itksnap-scp itksnap-https itksnap-http itksnap-fw)
    STRING(APPEND CPACK_NSIS_EXTRA_INSTALL_COMMANDS "
      WriteRegStr HKCR '${_scheme}' '' 'URL: ITK-SNAP ${_scheme}'
      WriteRegStr HKCR '${_scheme}' 'URL Protocol' ''
      WriteRegStr HKCR '${_scheme}\\\\DefaultIcon' '' '$INSTDIR\\\\bin\\\\ITK-SNAP.exe,0'
      WriteRegStr HKCR '${_scheme}\\\\shell\\\\open\\\\command' '' '$INSTDIR\\\\bin\\\\ITK-SNAP.exe --url \\\"%1\\\"'
      ")
    STRING(APPEND CPACK_NSIS_EXTRA_UNINSTALL_COMMANDS "
      DeleteRegKey HKCR '${_scheme}'
      ")
  endforeach()

  # Try setting the MSVC environment so we can debug from MSVC
  set_target_properties(ITK-SNAP PROPERTIES VS_DEBUGGER_WORKING_DIRECTORY "$<TARGET_FILE_DIR:ITK-SNAP>"
                                            VS_DEBUGGER_COMMAND           "$<TARGET_FILE:ITK-SNAP>"
                                            VS_DEBUGGER_ENVIRONMENT       "PATH=%PATH%;${VTK_DIR}/bin/Debug;${Qt6_DIR}/../../../bin;")

ELSE()

  # On Linux, we generate forward shared executable
  SUBDIRS(Utilities/Forwarding)

  SET(SNAP_EXE "ITK-SNAP")
  SET(SNAP_MAIN_INSTALL_DIR lib/snap-${SNAP_VERSION_FULL})
  SET(SNAP_DATA_INSTALL_DIR ${SNAP_MAIN_INSTALL_DIR})
  SET(CPACK_PACKAGE_EXECUTABLES "itksnap" "ITK-SNAP")
  INSTALL(TARGETS ${SNAP_BUNDLE_NAME} RUNTIME DESTINATION ${SNAP_MAIN_INSTALL_DIR})

  # Use Qt deployment script to take care of plugins
  set(executable_path "${SNAP_MAIN_INSTALL_DIR}/${SNAP_BUNDLE_NAME}")

  qt_generate_deploy_script(
      TARGET ${SNAP_BUNDLE_NAME}
      OUTPUT_SCRIPT deploy_script
      CONTENT "
  qt_deploy_runtime_dependencies(
      EXECUTABLE \"${executable_path}\"
      GENERATE_QT_CONF
      LIB_DIR \"${SNAP_MAIN_INSTALL_DIR}\"
      PLUGINS_DIR \"${SNAP_MAIN_INSTALL_DIR}\"
      VERBOSE
  )
  qt_deploy_translations(
      CATALOGS qtbase
      LOCALES ${QT_I18N_TRANSLATED_LANGUAGES_STRING}
  )")
  install(SCRIPT ${deploy_script})

ENDIF()


#--------------------------------------------------------------------------------
# Configure Doxygen
find_package(Doxygen OPTIONAL_COMPONENTS dot)
if (DOXYGEN_FOUND)
  # set(DOXYGEN_USE_MDFILE_AS_MAINPAGE "${CMAKE_SOURCE_DIR}/README.md")
  set(DOXYGEN_PROJECT_LOGO "${CMAKE_SOURCE_DIR}/GUI/Qt/Resources/logo_square.png")
  set(DOXYGEN_GENERATE_TREEVIEW YES)
  set(DOXYGEN_HIDE_UNDOC_RELATIONS NO)
  set(DOXYGEN_HAVE_DOT YES)
  set(DOXYGEN_DOT_NUM_THREADS 8)
  set(DOXYGEN_UML_LOOK YES)
  set(DOXYGEN_UML_LIMIT_NUM_FIELDS 50)
  set(DOXYGEN_TEMPLATE_RELATIONS YES)
  set(DOXYGEN_DOT_IMAGE_FORMAT svg)
  set(DOXYGEN_INTERACTIVE_SVG YES)
  set(DOXYGEN_DOT_GRAPH_MAX_NODES 100)
  set(DOXYGEN_DOT_TRANSPARENT YES)

  doxygen_add_docs(doc
    ${CMAKE_SOURCE_DIR}
    COMMENT "Generating doxygen documentation for ${PROJECT_NAME}"
  )
endif (DOXYGEN_FOUND)



#--------------------------------------------------------------------------------
# Configure CPack

# Which generator to use
IF(APPLE)
  # Above
ELSEIF(WIN32)
  SET(CPACK_GENERATOR NSIS)
  SET(CPACK_EXTENSION "exe")
ELSE(APPLE)
  SET(CPACK_GENERATOR TGZ)
  SET(CPACK_EXTENSION "tar.gz")
ENDIF(APPLE)

#--------------------------------------------------------------------------------
# Construct the name of the package
SET(CPACK_PACKAGE_FILE_NAME_WEXT "${CPACK_PACKAGE_FILE_NAME}.${CPACK_EXTENSION}")

# Write the package name to a file in the build directory - to help external tools
# know what the current package name is expected to be
CONFIGURE_FILE(
    ${CMAKE_CURRENT_SOURCE_DIR}/Utilities/package_info.json
    ${CMAKE_CURRENT_BINARY_DIR}/package_info.json
    @ONLY)

#--------------------------------------------------------------------------------
# Uploading code to SourceForge
#--------------------------------------------------------------------------------

#--------------------------------------------------------------------------------
# Configure SCP

FIND_PROGRAM(SCP_PROGRAM NAMES scp DOC "Location of the scp program (optional)")
MARK_AS_ADVANCED(SCP_PROGRAM)

# sftp is used to create the destination folder before uploading, since the
# SourceForge file release server offers no shell and scp cannot create it
FIND_PROGRAM(SFTP_PROGRAM NAMES sftp DOC "Location of the sftp program (optional)")
MARK_AS_ADVANCED(SFTP_PROGRAM)

SET(SCP_ARGUMENTS "-v" CACHE STRING "Optional arguments to the scp command for uploads to SourceForge")
MARK_AS_ADVANCED(SCP_ARGUMENTS)

SET(SCP_USERNAME "" CACHE STRING "SourceForge.net account id for uploads")
MARK_AS_ADVANCED(SCP_USERNAME)

# The branch in nightly and experimental package names. A pull request build
# checks out a merge commit with no branch ("HEAD"), so GitHub's name for the
# pull request branch is used instead. A "/" would make the upload path a
# folder that does not exist.
SET(SNAP_PACKAGE_BRANCH "${SNAP_VERSION_GIT_BRANCH}")
IF(NOT "$ENV{GITHUB_HEAD_REF}" STREQUAL "")
  SET(SNAP_PACKAGE_BRANCH "$ENV{GITHUB_HEAD_REF}")
ENDIF()
STRING(REPLACE "/" "-" SNAP_PACKAGE_BRANCH "${SNAP_PACKAGE_BRANCH}")

SET(NIGHTLY_TARGET "itksnap-nightly-${SNAP_PACKAGE_BRANCH}-${CPACK_SYSTEM_NAME}.${CPACK_EXTENSION}")
SET(EXPERIMENTAL_TARGET "itksnap-experimental-${SNAP_PACKAGE_BRANCH}-${CPACK_SYSTEM_NAME}.${CPACK_EXTENSION}")
SET(RELEASE_TARGET "${CPACK_SOURCE_PACKAGE_FILE_NAME}-${CPACK_SYSTEM_NAME}.${CPACK_EXTENSION}")

SET(SCP_HOST "frs.sourceforge.net")
SET(SCP_ROOT_DIR "/home/frs/project/itk-snap/itk-snap")
SET(SCP_ROOT "${SCP_HOST}:${SCP_ROOT_DIR}")

#--------------------------------------------------------------------------------
# Create targets

# Add a target that uploads the package to SCP_ROOT/subdir/dest_name, first
# creating SCP_ROOT/subdir if it does not exist. In an sftp batch file, the
# leading '-' makes sftp ignore the error from mkdir if the folder exists.
FUNCTION(SNAP_ADD_UPLOAD_TARGET target subdir dest_name)
  SET(batch_file "${SNAP_BINARY_DIR}/${target}_mkdir.sftp")
  FILE(WRITE "${batch_file}" "-mkdir \"${SCP_ROOT_DIR}/${subdir}\"\n")
  ADD_CUSTOM_TARGET(${target}
    VERBATIM
    COMMAND "${SFTP_PROGRAM}" -o BatchMode=yes ${SCP_ARGUMENTS} -b "${batch_file}"
      ${SCP_USERNAME},itk-snap@${SCP_HOST}
    COMMAND "${SCP_PROGRAM}" -o BatchMode=yes ${SCP_ARGUMENTS}
      ${CPACK_PACKAGE_FILE_NAME_WEXT} ${SCP_USERNAME},itk-snap@${SCP_ROOT}/${subdir}/${dest_name}
    DEPENDS ${CPACK_TARGET}
    WORKING_DIRECTORY ${SNAP_BINARY_DIR}
    COMMENT "Uploading package ${CPACK_PACKAGE_FILE_NAME_WEXT} to SourceForge.net as ${subdir}/${dest_name}")
ENDFUNCTION()

SNAP_ADD_UPLOAD_TARGET(itksnap_upload_nightly Nightly ${NIGHTLY_TARGET})
SNAP_ADD_UPLOAD_TARGET(itksnap_upload_experimental Experimental ${EXPERIMENTAL_TARGET})
SNAP_ADD_UPLOAD_TARGET(itksnap_upload_release ${SNAP_VERSION_FULL} ${RELEASE_TARGET})


#--------------------------------------------------------------------------------
# Set up package target
include(CPack)


#--------------------------------------------------------------------------------
# OPTIONAL INCLUDE-WHAT-YOU-USE code checker
#--------------------------------------------------------------------------------
OPTION(SNAP_USE_IWYU "Perform code profiling using include-what-you-use tool" OFF)
MARK_AS_ADVANCED(SNAP_USE_IWYU)

IF(SNAP_USE_IWYU)
  FIND_PROGRAM(IWYU_PATH NAMES include-what-you-use iwyu)
  if(NOT IWYU_PATH)
    message(FATAL_ERROR "Could not find the program include-what-you-use")
  endif()

  set_property(TARGET ${SNAP_BUNDLE_NAME} PROPERTY CXX_INCLUDE_WHAT_YOU_USE ${IWYU_PATH})
ENDIF()

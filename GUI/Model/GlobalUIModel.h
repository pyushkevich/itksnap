/*=========================================================================

  Program:   ITK-SNAP
  Module:    $RCSfile: Filename.cxx,v $
  Language:  C++
  Date:      $Date: 2010/10/18 11:25:44 $
  Version:   $Revision: 1.12 $
  Copyright (c) 2011 Paul A. Yushkevich

  This file is part of ITK-SNAP

  ITK-SNAP is free software: you can redistribute it and/or modify
  it under the terms of the GNU General Public License as published by
  the Free Software Foundation, either version 3 of the License, or
  (at your option) any later version.

  This program is distributed in the hope that it will be useful,
  but WITHOUT ANY WARRANTY; without even the implied warranty of
  MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE.  See the
  GNU General Public License for more details.

  You should have received a copy of the GNU General Public License
  along with this program.  If not, see <http://www.gnu.org/licenses/>.

=========================================================================*/

#ifndef GLOBALUIMODEL_H
#define GLOBALUIMODEL_H

#include <SNAPCommon.h>
#include <SNAPEvents.h>
#include <AbstractModel.h>
#include <UIState.h>
#include <PropertyModel.h>
#include <ColorLabelPropertyModel.h>

class IRISApplication;
class SNAPAppearanceSettings;
class GenericSliceModel;
class OrthogonalSliceCursorNavigationModel;
class PolygonDrawingModel;
class AnnotationModel;
class InteractiveRegistrationModel;
class SliceInteractionCoordinator;
class SliceWindowCoordinator;
class UserRequestQueue;
class GuidedNativeImageIO;
class SystemInterface;
class GlobalState;
class AbstractOpenImageDelegate;
class IRISWarningList;
class IntensityCurveModel;
class LayerSelectionModel;
class ColorMapModel;
class ImageInfoModel;
class Generic3DModel;
class LabelEditorModel;
class ConcreteColorLabelPropertyModel;
class CursorInspectionModel;
class SnakeROIModel;
class SnakeWizardModel;
class SnakeROIResampleModel;
class ProgressReporterDelegate;
class ReorientImageModel;
class DisplayLayoutModel;
class PaintbrushModel;
class PaintbrushSettingsModel;
class PolygonSettingsModel;
class LayerGeneralPropertiesModel;
class SynchronizationModel;
class CursorHistoryModel;
class LabelPickingModel;
class SnakeParameterModel;
class MeshExportModel;
class MeshImportModel;
class GlobalPreferencesModel;
class GlobalDisplaySettings;
class ImageIOWizardModel;
class ImageWrapperBase;
class ColorLabelQuickListModel;
class InterpolateLabelModel;
class RegistrationModel;
class DistributedSegmentationModel;
class SmoothLabelsModel;
class VoxelChangeReportModel;
class DeepLearningSegmentationModel;
class DLSInteractionModel;
class DLSObjectInteractionModel;
class DLSSimpleInteractionModel;
namespace dls_model { struct RemoteModelMetadata; }

namespace itk
{
class Command;
}


class SystemInfoDelegate;


/**


  */
class GlobalUIModel : public AbstractModel
{

public:

  typedef AbstractModel Superclass;
  typedef GlobalUIModel Self;
  typedef SmartPtr<Self> Pointer;
  typedef SmartPtr<const Self> ConstPointer;

  itkNewMacro(Self)
  itkTypeMacro(GlobalUIModel, AbstractModel)


  // Events fired by this object
  FIRES(CursorUpdateEvent)
  FIRES(LayerChangeEvent)
  FIRES(LinkedZoomUpdateEvent)
  FIRES(LabelUnderCursorChangedEvent)
  FIRES(ToolbarModeChangedEvent)

  // Fired when the list of deep learning models may have changed, e.g., when
  // we connect to a server (see GetDLSModelIds)
  itkEventMacro(DLSModelListChangeEvent, IRISEvent)
  FIRES(DLSModelListChangeEvent)



  irisGetMacro(Driver, IRISApplication *)

  irisGetMacro(AppearanceSettings, SNAPAppearanceSettings *)

  /**
   * Get the global display settings (thumbnail properties, etc.). Changes to
   * these settings take effect right away, e.g., in the preferences dialog
   */
  irisGetMacro(GlobalDisplaySettings, GlobalDisplaySettings *)

  /** Update the global display settings (thumbnail properties, etc.) */
  void SetGlobalDisplaySettings(const GlobalDisplaySettings *settings);

  irisGetMacro(SliceCoordinator, SliceWindowCoordinator *)

  // Convenience access to the SystemInfterface
  SystemInterface *GetSystemInterface() const;

  // I don't know why this is in a separate class
  GlobalState *GetGlobalState() const;

  /**
   * Load the global user preferences at startup. This high-level method
   * loads the preference file into m_SystemInterface and then pulls out
   * of the registry folders various settings.
   *
   * TODO: this is coded badly. SystemInterface is a poorly designed class
   * that combines low-level and high-level functionality. It needs to be
   * recoded
   */
  void LoadUserPreferences();

  /**
   * Save user preferences to disk before quitting the application
   */
  void SaveUserPreferences();

  GenericSliceModel *GetSliceModel(unsigned int i) const
    { return m_SliceModel[i]; }

  /** Get the model that handles the mouse in each slice view */
  SliceInteractionCoordinator *GetSliceInteractionCoordinator(unsigned int i) const
    { return m_SliceInteractionCoordinator[i]; }

  /** Get the queue that the models ask the user questions through */
  UserRequestQueue *GetUserRequestQueue() const { return m_UserRequestQueue; }

  /** Get the slice navigation model for each slice */
  OrthogonalSliceCursorNavigationModel *
  GetCursorNavigationModel(unsigned int i) const
    { return m_CursorNavigationModel[i]; }

  /** Get the polygon drawing model for each slice */
  PolygonDrawingModel *GetPolygonDrawingModel(unsigned int i) const
  {
    return m_PolygonDrawingModel[i];
  }

  /** Get the polygon drawing model for each slice */
  SnakeROIModel *GetSnakeROIModel(unsigned int i) const
  {
    return m_SnakeROIModel[i];
  }

  PaintbrushModel *GetPaintbrushModel(unsigned int i) const
  {
    return m_PaintbrushModel[i];
  }

  /** Get the annotation model for each slice */
  AnnotationModel *GetAnnotationModel(unsigned int i) const
  {
    return m_AnnotationModel[i];
  }

  /** Get the interactive registration model for each slice */
  InteractiveRegistrationModel *GetInteractiveRegistrationModel(unsigned int i) const
  {
    return m_InteractiveRegistrationModel[i];
  }

  /** Get the model for intensity curve navigation */
  irisGetMacro(IntensityCurveModel, IntensityCurveModel *)

  /** Get the model for color map interation */
  irisGetMacro(ColorMapModel, ColorMapModel *)

  /** Get the model for obtaining image info for layers */
  irisGetMacro(ImageInfoModel, ImageInfoModel *)

  /** Get the model for selecting channels in a multi-channel image */
  irisGetMacro(LayerGeneralPropertiesModel, LayerGeneralPropertiesModel *)

  /** Get the model encapsulating the main images and all overlays */
  irisGetMacro(LoadedLayersSelectionModel, LayerSelectionModel *)

  /** Get the model for 3D window interaction */
  irisGetMacro(Model3D, Generic3DModel *)

  /** Get the model for the label editor */
  irisGetMacro(LabelEditorModel, LabelEditorModel *)

  /** Get the model for image reorientation */
  irisGetMacro(ReorientImageModel, ReorientImageModel *)

  /** Get the model that handles UI for the cursor inspector */
  irisGetMacro(CursorInspectionModel, CursorInspectionModel *)

  /** The model that handles snake wizard interaction */
  irisGetMacro(SnakeWizardModel, SnakeWizardModel *)

  /** The model handling display layout properties */
  irisGetMacro(DisplayLayoutModel, DisplayLayoutModel *)

  /** Model for managing paintbrush settings */
  irisGetMacro(PaintbrushSettingsModel, PaintbrushSettingsModel *)

  /** Model for managing polygon settings */
  irisGetMacro(PolygonSettingsModel, PolygonSettingsModel *)

  /** Model for multi-session sync (null if ITK-SNAP is built without SNAP_WITH_IPC) */
  irisGetMacro(SynchronizationModel, SynchronizationModel *)

  /** The history of cursor positions, for the back/forward/reset buttons */
  irisGetMacro(CursorHistoryModel, CursorHistoryModel *)

  /** Picking the active and paint over labels by clicking on a voxel */
  irisGetMacro(LabelPickingModel, LabelPickingModel *)

  /** Model for snake parameter editing */
  irisGetMacro(SnakeParameterModel, SnakeParameterModel *)

  /** Model for the snake ROI resampling */
  irisGetMacro(SnakeROIResampleModel, SnakeROIResampleModel *)

  /** Model for the mesh export wizard */
  irisGetMacro(MeshExportModel, MeshExportModel *)

  /** Model for the mesh import wizard */
  irisGetMacro(MeshImportModel, MeshImportModel *)

  /** Model for the preferences dialog */
  irisGetMacro(GlobalPreferencesModel, GlobalPreferencesModel *)

  /** Model for the list of recently used color labels */
  irisGetMacro(ColorLabelQuickListModel, ColorLabelQuickListModel *)

  /** Model for the interpolate labels dialog */
  irisGetMacro(InterpolateLabelModel, InterpolateLabelModel *)

  /** Model for image registration */
  irisGetMacro(RegistrationModel, RegistrationModel *)

  /** Model for distributed image segmentation (null if built without SNAP_WITH_DSS) */
  irisGetMacro(DistributedSegmentationModel, DistributedSegmentationModel *)

  /** Model for external deep learning segmentation (null if built without SNAP_WITH_DLS) */
  irisGetMacro(DeepLearningSegmentationModel, DeepLearningSegmentationModel *)

  /** The AI brush's objects (#217), for 3D deep learning models */
  irisGetMacro(DLSObjectInteractionModel, DLSObjectInteractionModel *)

  /** The AI brush without objects, for other deep learning models */
  irisGetMacro(DLSSimpleInteractionModel, DLSSimpleInteractionModel *)

  /**
    What the tools with an AI mode (the paintbrush and the polygon) need to
    know about the deep learning models. They ask here, and not the deep
    learning segmentation model, which is not there if ITK-SNAP is built
    without SNAP_WITH_DLS. In that case there are just no models.

    This gives the ids of the models on the server, in the order listed by the
    server. It is empty when we are not connected or when deep learning
    segmentation is not active. There is no network access here.
    */
  std::vector<std::string> GetDLSModelIds() const;

  /** The description of a deep learning model, or nullptr if there is no such
      model. This is cheap enough to call on every mouse event */
  const dls_model::RemoteModelMetadata *FindDLSModelMetadata(const std::string &model_id) const;

  /** Make deep learning segmentation active, i.e., connect to the server. This
      is called when a tool is put in the AI mode */
  void ActivateDLS();

  /**
    The interaction model for the AI brush and lasso with a deep learning
    model: the objects for 3D models that can restore their state, and the
    simple model (no objects) otherwise. Returns nullptr if ITK-SNAP is built
    without SNAP_WITH_DLS
    */
  DLSInteractionModel *GetDLSInteractionModel(const std::string &model_id);

  /**
    The interaction model of the AI tool in use, i.e., the paintbrush in AI
    mode or the polygon tool in deep learning mode, for the deep learning model
    chosen for that tool. Returns nullptr if neither tool is in use with AI.
    The AI brush works along the slice axes, so it isn't used when the main
    image is shown with free rotation (the paintbrush then paints as usual).
    */
  DLSInteractionModel *GetActiveDLSInteractionModel();

  // issue #24
  /** Model for label smoothing dialog */
  irisGetMacro(SmoothLabelsModel, SmoothLabelsModel *)

  /** Model for voxel change report dialog */
  irisGetMacro(VoxelChangeReportModel, VoxelChangeReportModel *)

  /**
    Check the state of the system. This class will issue StateChangeEvent()
    when one of the flags has changed. This method can be used together with
    the SNAPUIFlag object to construct listeners to complex state changes.
   */
  bool CheckState(UIState state);

  /** Get the model for the cursor coordinates */
  irisGetMacro(CursorPositionModel, AbstractRangedIntVec3Property *)

  /** Get the model for 4D image time point */
  irisGetMacro(CursorTimePointModel, AbstractRangedUIntProperty *)

  /** Get the model for whether the workspace has 3D or 4D image data */
  irisGetMacro(WorkspaceIs4DModel, AbstractSimpleBooleanProperty *)

  /** Get the models for the snake ROI */
  irisGetMacro(SnakeROIIndexModel, AbstractRangedUIntVec3Property *)
  irisGetMacro(SnakeROISizeModel, AbstractRangedUIntVec3Property *)

  /** Get the model for the snake mode segmentation carry over behavior */
  irisSimplePropertyAccessMacro(SnakeROISeedWithCurrentSegmentation, bool)

  /** A model for overall segmentation opacity (int, range 0..100) */
  irisRangedPropertyAccessMacro(SegmentationOpacity, int)

  /** A model for the segmentation visibility on/off state */
  irisSimplePropertyAccessMacro(SegmentationVisibility, bool)

  /** Method to toggle overlay visibility (all or selected overlays) */
  void ToggleOverlayVisibility();

  /** Method to adjust overlay opacity (all or selected overlays) */
  void AdjustOverlayOpacity(int delta);

  /** Get a list of k recent "things" that are tracked in history */
  std::vector<std::string> GetRecentHistoryItems(const char *historyCategory,
                                                 unsigned int k = 5, bool global_history = true);

  /** Check if a particular history is empty */
  bool IsHistoryEmpty(const char *historyCategory);

  typedef AbstractPropertyModel< std::vector<std::string> > AbstractHistoryModel;

  /** A quick-access method to the global history models, same as calling the
   * GetGlobalHistoryModel() in the HistoryManager() */
  AbstractHistoryModel *GetHistoryModel(const std::string &category);

  /** Get the progress command */
  irisGetMacro(ProgressCommand, itk::Command *)

  /** Get and set the progress reporter delegate */
  irisGetSetMacro(ProgressReporterDelegate, ProgressReporterDelegate *)

  /** Get and set the last screenshot filename */
  irisGetSetMacro(LastScreenshotFileName, std::string)

  /** Generate a suggested filename for saving screenshots, by incrementing
   *  from thelast saved screenshot filename */
  std::string GenerateScreenshotFilename();

  /**
   * Create a temporary model for saving an image layer to a file, to use in
   * conjunction with an IO wizard. We pass in the Layer and the LayerRole
   */
  SmartPtr<ImageIOWizardModel> CreateIOWizardModelForSave(
      ImageWrapperBase *layer, LayerRole role, bool crntTPOnly = false);

  /**
   * Perform an animation step
   */
  void AnimateLayerComponents();

  /** Increment the current color label (delta = 1 or -1) */
  void IncrementDrawingColorLabel(int delta);

  /** Increment the draw over color label (delta = 1 or -1) */
  void IncrementDrawOverColorLabel(int delta);

  /** Auto-adjust contrast in all image layers */
  void AutoContrastAllLayers();

  /** Auto-adjust contrast in all image layers */
  void ResetContrastAllLayers();

  /** A function for switching between segmentation layers when there multiple */
  void CycleSelectedSegmentationLayer(int direction);

  /** A function for UI to get the default 4D replay interval */
  int GetDefault4DReplayInterval() const;

  /** A function for UI to swtich foreground and background labels */
  void SwitchForegroundBackgroundLabels();


protected:

  GlobalUIModel();
  ~GlobalUIModel();

  // Callback for reporting progress
  void ProgressCallback(itk::Object *source, const itk::EventObject &event);

  SmartPtr<IRISApplication> m_Driver;

  SmartPtr<SNAPAppearanceSettings> m_AppearanceSettings;

  SmartPtr<GlobalDisplaySettings> m_GlobalDisplaySettings;

  // Apply the display settings that the slice views and image layers use.
  // Unless forced, only the settings that changed since the last call are
  // applied, since applying them redraws all the views
  void ApplyGlobalDisplaySettings(bool force);
  void OnGlobalDisplaySettingsChange();

  // The display settings last applied, and whether they are being replaced
  std::string m_AppliedDisplayRAI[3];
  int m_AppliedInterpolationMode = -1;
  bool m_CopyingGlobalDisplaySettings = false;

  // Apply a change to the default behaviors that affects loaded layers
  void OnHideFileExtensionsChange();

  // A set of three slice models, representing the UI state of each
  // of the 2D slice panels the user interacts with
  SmartPtr<GenericSliceModel> m_SliceModel[3];

  // Models that pass the mouse events of each slice view to the interaction modes
  SmartPtr<SliceInteractionCoordinator> m_SliceInteractionCoordinator[3];

  // The questions that the models ask the user
  SmartPtr<UserRequestQueue> m_UserRequestQueue;

  // A set of models that support cursor navigation
  SmartPtr<OrthogonalSliceCursorNavigationModel> m_CursorNavigationModel[3];

  // Models for polygon drawing
  SmartPtr<PolygonDrawingModel> m_PolygonDrawingModel[3];

  // Models for snake ROI drawing
  SmartPtr<SnakeROIModel> m_SnakeROIModel[3];

  // Models for paintbrush drawing
  SmartPtr<PaintbrushModel> m_PaintbrushModel[3];

  // Models for annotation
  SmartPtr<AnnotationModel> m_AnnotationModel[3];

  // Models for interactive registration
  SmartPtr<InteractiveRegistrationModel> m_InteractiveRegistrationModel[3];

  // Window coordinator
  SmartPtr<SliceWindowCoordinator> m_SliceCoordinator;

  // Model for intensity curve manipulation
  SmartPtr<IntensityCurveModel> m_IntensityCurveModel;

  // Model for color map manipulation
  SmartPtr<ColorMapModel> m_ColorMapModel;

  // Model for image info interaction
  SmartPtr<ImageInfoModel> m_ImageInfoModel;

  // Model for multi-channel image component selection
  SmartPtr<LayerGeneralPropertiesModel> m_LayerGeneralPropertiesModel;

  // Layer selection model encapsulating the main image and overlays
  SmartPtr<LayerSelectionModel> m_LoadedLayersSelectionModel;

  // Label editor model
  SmartPtr<LabelEditorModel> m_LabelEditorModel;

  // Reorient image model
  SmartPtr<ReorientImageModel> m_ReorientImageModel;

  // Cursor interaction model
  SmartPtr<CursorInspectionModel> m_CursorInspectionModel;

  // 3D Model
  SmartPtr<Generic3DModel> m_Model3D;

  // The snake wizard model
  SmartPtr<SnakeWizardModel> m_SnakeWizardModel;

  // Display layout model
  SmartPtr<DisplayLayoutModel> m_DisplayLayoutModel;

  // Paintbrush settings
  SmartPtr<PaintbrushSettingsModel> m_PaintbrushSettingsModel;

  // Polygon settings
  SmartPtr<PolygonSettingsModel> m_PolygonSettingsModel;

  // Synchronization
  SmartPtr<SynchronizationModel> m_SynchronizationModel;

  // History of cursor positions
  SmartPtr<CursorHistoryModel> m_CursorHistoryModel;

  // Picking labels by clicking on a voxel
  SmartPtr<LabelPickingModel> m_LabelPickingModel;

  // Snake parameters
  SmartPtr<SnakeParameterModel> m_SnakeParameterModel;

  // Snake resampling model
  SmartPtr<SnakeROIResampleModel> m_SnakeROIResampleModel;

  // Model for the quick list of recently used labels
  SmartPtr<ColorLabelQuickListModel> m_ColorLabelQuickListModel;

  // Model for the label interpolation dialog
  SmartPtr<InterpolateLabelModel> m_InterpolateLabelModel;

  // Model for image registration
  SmartPtr<RegistrationModel> m_RegistrationModel;

  // Model for DSS
  SmartPtr<DistributedSegmentationModel> m_DistributedSegmentationModel;

         // Model for DSS
  SmartPtr<DeepLearningSegmentationModel> m_DeepLearningSegmentationModel;

  // Models for the AI brush and lasso, with and without objects
  SmartPtr<DLSObjectInteractionModel> m_DLSObjectInteractionModel;
  SmartPtr<DLSSimpleInteractionModel> m_DLSSimpleInteractionModel;

  // Issue #24: Model for Label Smoothing
  SmartPtr<SmoothLabelsModel> m_SmoothLabelsModel;

  // Issue #24: Voxel Change Report Model
  SmartPtr<VoxelChangeReportModel> m_VoxelChangeReportModel;

  // Current coordinates of the cursor
  SmartPtr<AbstractRangedIntVec3Property> m_CursorPositionModel;
  bool GetCursorPositionValueAndRange(Vector3i &value, NumericValueRange<Vector3i> *range);
  void SetCursorPosition(Vector3i value);

  // Current time point of the cursor
  SmartPtr<AbstractRangedUIntProperty> m_CursorTimePointModel;
  bool GetCursorTimePointValueAndRange(
      unsigned int &value, NumericValueRange<unsigned int> *range);
  void SetCursorTimePoint(unsigned int value);

  // Whether or not the workspace has a time dimension
  SmartPtr<AbstractSimpleBooleanProperty> m_WorkspaceIs4DModel;
  bool GetWorkspaceIs4DValue(bool &value);

  // Current ROI for snake mode
  SmartPtr<AbstractRangedUIntVec3Property> m_SnakeROIIndexModel;
  bool GetSnakeROIIndexValueAndRange(
      Vector3ui &value, NumericValueRange<Vector3ui> *range);
  void SetSnakeROIIndexValue(Vector3ui value);

  SmartPtr<AbstractRangedUIntVec3Property> m_SnakeROISizeModel;
  bool GetSnakeROISizeValueAndRange(
      Vector3ui &value, NumericValueRange<Vector3ui> *range);
  void SetSnakeROISizeValue(Vector3ui value);

  // What happens to segmentation on entering snake mode
  SmartPtr<AbstractSimpleBooleanProperty> m_SnakeROISeedWithCurrentSegmentationModel;
  bool GetSnakeROISeedWithCurrentSegmentationValue(bool &value);
  void SetSnakeROISeedWithCurrentSegmentationValue(bool value);

  // The model for the mesh export wizard
  SmartPtr<MeshExportModel> m_MeshExportModel;

  // The model for the mesh import wizard
  SmartPtr<MeshImportModel> m_MeshImportModel;

  // Global preferences model
  SmartPtr<GlobalPreferencesModel> m_GlobalPreferencesModel;

  // A pointer to the progress reporter delegate object
  ProgressReporterDelegate *m_ProgressReporterDelegate;

  // An ITK command used to handle progress
  SmartPtr<itk::Command> m_ProgressCommand;

  // Screenshot filename
  std::string m_LastScreenshotFileName;

  // Segmentation opacity and visibility models
  SmartPtr<AbstractRangedIntProperty> m_SegmentationOpacityModel;
  SmartPtr<AbstractSimpleBooleanProperty> m_SegmentationVisibilityModel;

  // Callbacks for the opacity model
  bool GetSegmentationOpacityValueAndRange(int &value, NumericValueRange<int> *domain);
  void SetSegmentationOpacityValue(int value);


};

#endif // GLOBALUIMODEL_H

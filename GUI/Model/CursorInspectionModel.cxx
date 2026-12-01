#include "CursorInspectionModel.h"
#include "GlobalUIModel.h"
#include "IRISApplication.h"
#include "GenericImageData.h"
#include "ColorLabelTable.h"
#include "IntensityCurveModel.h"
#include "ColorMapModel.h"
#include "DisplayLayoutModel.h"

#include <iomanip>

/**
  The domain used to present intensity information about the voxel under
  the cursor

  TODO: eventually, it would be nice to have a tree display for multi-component
  data, so that we can see the values of all components at once.
  */
CurrentVoxelInfoItemSetDomain
::CurrentVoxelInfoItemSetDomain(GlobalUIModel *model, int role_filter)
  : Superclass(model ? model->GetDriver() : NULL, role_filter), m_Model(model)
{
}

LayerCurrentVoxelInfo
CurrentVoxelInfoItemSetDomain
::GetDescription(const LayerIterator &it) const
{
  // The output structure
  LayerCurrentVoxelInfo vox;

  // Set the name
  vox.LayerName = it.GetLayer()->GetNickname().c_str();

  // Make sure that the layer is initialized
  if(it.GetLayer()->IsInitialized())
    {
    // Get the intensity under the cursor for this layer
    vnl_vector<double> v;
    ImageWrapperBase::DisplayPixelType disprgb;
    vox.isInsideImage =
        it.GetLayer()->GetVoxelUnderCursorDisplayedValueAndAppearance(v, disprgb);

    // Use good old sprintf!
    char buffer[64] = "";

    // Outside of the image, there is no value to show (#193)
    if(vox.isInsideImage)
      {
      if(v.size() == 1)
        snprintf(buffer, 64, "%.4g", v[0]);
      else if(v.size() == 2)
        snprintf(buffer, 64, "%.4g,%.4g", v[0], v[1]);
      else if(v.size() == 3)
        snprintf(buffer, 64, "%.4g,%.4g,%.4g", v[0], v[1], v[2]);
      }

    vox.IntensityValue = buffer;

    // Get the displayed color
    vox.Color = Vector3ui(disprgb[0], disprgb[1], disprgb[2]);

    // Is the layer selected?
    bool stacked = m_Model->GetDisplayLayoutModel()->GetSliceViewLayerLayoutModel()->GetValue() == LAYOUT_STACKED;
    vox.isSelectedGroundLayer =
        stacked && (
          it.GetLayer()->GetUniqueId() ==
          m_Driver->GetGlobalState()->GetSelectedLayerId());

    // Is the layer sticky?
    vox.isSticky = it.GetLayer()->IsSticky();

    // Return the description
    return vox;
    }
  else
    {
    vox.IntensityValue = "";
    vox.Color = Vector3ui(0);
    vox.isSelectedGroundLayer = false;
    vox.isSticky = false;
    vox.isInsideImage = false;
    }

  return vox;
}

CursorInspectionModel::CursorInspectionModel()
{
  // Create the child models
  m_LabelUnderTheCursorIdModel = wrapGetterSetterPairAsProperty(
        this, &CursorInspectionModel::GetLabelUnderTheCursorIdValue);

  m_LabelUnderTheCursorTitleModel = wrapGetterSetterPairAsProperty(
        this, &CursorInspectionModel::GetLabelUnderTheCursorTitleValue);

  // Create the child model for the intensity list
  m_VoxelAtCursorModel = ConcreteLayerVoxelAtCursorModel::New();
}

void CursorInspectionModel::SetParentModel(GlobalUIModel *parent)
{
  // Set the parent
  m_Parent = parent;

  // Get the app
  IRISApplication *app = parent->GetDriver();

  // Initialize the layer voxel list model
  int role =
      MAIN_ROLE |
      OVERLAY_ROLE |
      SNAP_ROLE;

  CurrentVoxelInfoItemSetDomain dom(parent, role);
  m_VoxelAtCursorModel->SetDomain(dom);

  // Make this model listen to events that affect its domain
  m_VoxelAtCursorModel->Rebroadcast(
        app, LayerChangeEvent(), DomainChangedEvent());
  m_VoxelAtCursorModel->Rebroadcast(
        this, ModelUpdateEvent(), DomainDescriptionChangedEvent());
  m_VoxelAtCursorModel->Rebroadcast(
        app, WrapperDisplayMappingChangeEvent(), DomainDescriptionChangedEvent());
  m_VoxelAtCursorModel->Rebroadcast(
        app, WrapperMetadataChangeEvent(), DomainDescriptionChangedEvent());

  m_VoxelAtCursorModel->Rebroadcast(
        app->GetGlobalState()->GetSelectedLayerIdModel(),
        ValueChangedEvent(), DomainDescriptionChangedEvent());

  m_VoxelAtCursorModel->Rebroadcast(
        app->GetGlobalState()->GetSelectedSegmentationLayerIdModel(),
        ValueChangedEvent(), DomainDescriptionChangedEvent());

  m_VoxelAtCursorModel->Rebroadcast(
        m_Parent->GetDisplayLayoutModel()->GetSliceViewLayerLayoutModel(),
        ValueChangedEvent(), DomainDescriptionChangedEvent());

  // Rebroadcast events from the parent as model update events. This could
  // have a little more granularity, but for the moment, mapping all these
  // events to a ModelUpdateEvent seems fine.
  Rebroadcast(app, CursorUpdateEvent(), ModelUpdateEvent());
  Rebroadcast(app, LayerChangeEvent(), ModelUpdateEvent());
  Rebroadcast(app->GetColorLabelTable(),
              SegmentationLabelChangeEvent(), ModelUpdateEvent());
  Rebroadcast(app, SegmentationChangeEvent(), ModelUpdateEvent());


}

// The label under the cursor is sampled through the segmentation's transform,
// like the intensities of the image layers. Otherwise, in free rotation mode,
// we would show the label of the unrotated voxel, not the one drawn under the
// cursor (#176)
static LabelType LabelUnderCursor(IRISApplication *app, LabelImageWrapper *seg)
{
  vnl_vector<double> v;
  seg->SampleIntensityAtReferenceIndex(
        to_itkIndex(app->GetCursorPosition()), seg->GetTimePointIndex(), false, v);
  return static_cast<LabelType>(v[0]);
}

bool CursorInspectionModel::GetLabelUnderTheCursorIdValue(LabelType &value)
{
  IRISApplication *app = m_Parent->GetDriver();
  LabelImageWrapper *seg = app->GetSelectedSegmentationLayer();
  if(seg)
    {
    value = LabelUnderCursor(app, seg);
    return true;
    }
  return false;
}

bool CursorInspectionModel::GetLabelUnderTheCursorTitleValue(std::string &value)
{
  IRISApplication *app = m_Parent->GetDriver();
  LabelImageWrapper *seg = app->GetSelectedSegmentationLayer();
  if(seg)
    {
    LabelType label = LabelUnderCursor(app, seg);
    value = app->GetColorLabelTable()->GetColorLabel(label).GetLabel();
    return true;
    }
  return false;
}



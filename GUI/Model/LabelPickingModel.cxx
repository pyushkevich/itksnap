#include "LabelPickingModel.h"
#include "GlobalUIModel.h"
#include "IRISApplication.h"
#include "LabelImageWrapper.h"
#include "ColorLabelTable.h"
#include "GlobalState.h"
#include "SNAPEvents.h"
#include "SNAPEventListenerCallbacks.h"
#include <cmath>

void LabelPickingModel::SetParentModel(GlobalUIModel *parent)
{
  m_Parent = parent;

  // The paint over mode can also be set in the label panel, so we listen to
  // its changes to know which background mode was used last
  AddListener(parent->GetDriver()->GetGlobalState()->GetDrawOverFilterModel(),
              ValueChangedEvent(), this, &Self::OnDrawOverFilterChange);
  AddListener(parent->GetDriver(), MainImageDimensionsChangeEvent(),
              this, &Self::OnMainImageChange);

  // We also keep track of the last active label that is not the clear label,
  // so we have something to go back to when the clear label is painted over
  AddListener(parent->GetDriver()->GetGlobalState()->GetDrawingColorLabelModel(),
              ValueChangedEvent(), this, &Self::OnDrawingColorLabelChange);
  this->OnDrawingColorLabelChange();
}

LabelType LabelPickingModel::GetLabelAtVoxel(const Vector3i &voxel) const
{
  LabelImageWrapper *seg = m_Parent->GetDriver()->GetSelectedSegmentationLayer();
  if(!seg)
    return 0;

  // Map the voxel into the segmentation, taking its transform into account,
  // and take the nearest voxel, like when the segmentation is drawn
  itk::ContinuousIndex<double, 3> ref_index, seg_index;
  for(unsigned int d = 0; d < 3; d++)
    ref_index[d] = voxel[d];
  seg->TransformReferenceCIndexToWrappedImageCIndex(ref_index, seg_index);

  itk::Index<3> index;
  for(unsigned int d = 0; d < 3; d++)
    index[d] = static_cast<itk::IndexValueType>(std::round(seg_index[d]));

  return seg->GetBufferedRegion().IsInside(index) ? seg->GetVoxel(index) : 0;
}

bool LabelPickingModel::PickActiveLabel(const Vector3i &voxel)
{
  if(!m_Parent->GetDriver()->GetSelectedSegmentationLayer())
    return false;

  LabelType label = this->GetLabelAtVoxel(voxel);
  m_LastPickedLabel = label;
  m_LastPickChangedOtherLabel = false;

  // A label that is in the segmentation but not in the label table can't be
  // made the active label
  if(!m_Parent->GetDriver()->GetColorLabelTable()->IsColorLabelValid(label))
    {
    m_LastPickResult = PICKED_UNDEFINED_LABEL;
    }
  else
    {
    GlobalState *gs = m_Parent->GetDriver()->GetGlobalState();
    gs->SetDrawingColorLabel(label);
    m_LastPickResult = PICKED_ACTIVE_LABEL;

    // Painting a label over itself does nothing, so if the paint over label
    // is the one just picked, we switch it to the background mode used last
    // (or the next one, if that is the clear label and we picked clear)
    if(gs->GetDrawOverFilter() == DrawOverFilter(PAINT_OVER_ONE, label))
      {
      DrawOverFilter filter = m_BackgroundDrawOverFilter;
      if(filter == DrawOverFilter(PAINT_OVER_ONE, label))
        filter = GetNextBackgroundDrawOverFilter(filter);
      gs->SetDrawOverFilter(filter);
      m_LastPickChangedOtherLabel = true;
      }
    }

  this->InvokeEvent(LabelPickedEvent());
  return true;
}

bool LabelPickingModel::PickPaintOver(const Vector3i &voxel)
{
  if(!m_Parent->GetDriver()->GetSelectedSegmentationLayer())
    return false;

  GlobalState *gs = m_Parent->GetDriver()->GetGlobalState();
  LabelType label = this->GetLabelAtVoxel(voxel);
  m_LastPickedLabel = label;
  m_LastPickChangedOtherLabel = false;

  DrawOverFilter filter;
  if(label != 0)
    {
    if(!m_Parent->GetDriver()->GetColorLabelTable()->IsColorLabelValid(label))
      {
      m_LastPickResult = PICKED_UNDEFINED_LABEL;
      this->InvokeEvent(LabelPickedEvent());
      return true;
      }
    filter = DrawOverFilter(PAINT_OVER_ONE, label);
    }
  else
    {
    // On background, we go back to the mode used last, and if it is already
    // set, we go on to the next one
    DrawOverFilter current = gs->GetDrawOverFilter();
    filter = IsBackgroundDrawOverFilter(current)
               ? GetNextBackgroundDrawOverFilter(current)
               : m_BackgroundDrawOverFilter;
    }

  // Same as above, painting a label over itself is no use, so if we are about
  // to paint over the active label, we change the active label instead: to the
  // clear label when a label is picked (so it gets erased), and to the last
  // active label we had when the clear label is picked on background
  if(filter == DrawOverFilter(PAINT_OVER_ONE, gs->GetDrawingColorLabel()))
    {
    LabelType active = 0;
    if(label == 0)
      {
      ColorLabelTable *clt = m_Parent->GetDriver()->GetColorLabelTable();
      active = clt->IsColorLabelValid(m_LastNonClearActiveLabel)
                 ? m_LastNonClearActiveLabel : clt->GetFirstValidLabel();
      }

    // If there is no label at all to paint with, we skip the clear label
    if(label == 0 && active == 0)
      {
      filter = GetNextBackgroundDrawOverFilter(filter);
      }
    else
      {
      gs->SetDrawingColorLabel(active);
      m_LastPickChangedOtherLabel = true;
      }
    }

  gs->SetDrawOverFilter(filter);
  m_LastPickedDrawOverFilter = filter;
  m_LastPickResult = PICKED_PAINT_OVER;
  this->InvokeEvent(LabelPickedEvent());
  return true;
}

bool LabelPickingModel::IsBackgroundDrawOverFilter(const DrawOverFilter &filter)
{
  return filter.CoverageMode != PAINT_OVER_ONE || filter.DrawOverLabel == 0;
}

DrawOverFilter LabelPickingModel::GetNextBackgroundDrawOverFilter(const DrawOverFilter &filter)
{
  // The order is clear label, all labels, all visible labels
  if(filter.CoverageMode == PAINT_OVER_ONE)
    return DrawOverFilter(PAINT_OVER_ALL, 0);
  else if(filter.CoverageMode == PAINT_OVER_ALL)
    return DrawOverFilter(PAINT_OVER_VISIBLE, 0);
  else
    return DrawOverFilter(PAINT_OVER_ONE, 0);
}

void LabelPickingModel::OnDrawOverFilterChange()
{
  DrawOverFilter filter = m_Parent->GetDriver()->GetGlobalState()->GetDrawOverFilter();
  if(IsBackgroundDrawOverFilter(filter))
    m_BackgroundDrawOverFilter = DrawOverFilter(filter.CoverageMode, 0);
}

void LabelPickingModel::OnDrawingColorLabelChange()
{
  LabelType label = m_Parent->GetDriver()->GetGlobalState()->GetDrawingColorLabel();
  if(label != 0)
    m_LastNonClearActiveLabel = label;
}

void LabelPickingModel::OnMainImageChange()
{
  m_BackgroundDrawOverFilter = DrawOverFilter(PAINT_OVER_ALL, 0);
}

#include "UIStateSnapshot.h"
#include "GenericImageData.h"
#include "ImageWrapperBase.h"
#include "IRISApplication.h"
#include "LabelImageWrapper.h"
#include "LayerIterator.h"

UIStateSnapshot::UIStateSnapshot(IRISApplication *driver)
  : m_Cursor(0)
{
  GlobalState *gs = driver->GetGlobalState();
  m_Tool = gs->GetToolbarMode();
  m_ActiveLabel = gs->GetDrawingColorLabel();

  if (!driver->IsMainImageLoaded())
    return;

  m_MainImage = driver->GetMainImage()->GetUniqueId();
  for (LayerIterator it(driver->GetCurrentImageData()); !it.IsAtEnd(); ++it)
    m_Layers.push_back(it.GetLayer()->GetUniqueId());

  if (LabelImageWrapper *seg = driver->GetSelectedSegmentationLayer())
  {
    m_Segmentation = seg->GetUniqueId();
    m_SegmentationTime = seg->GetImageBase()->GetMTime();
  }

  m_TimePoint = driver->GetCursorTimePoint();
  m_Cursor = driver->GetCursorPosition();
}

int
UIStateSnapshot::GetChanges(const UIStateSnapshot &other) const
{
  int changes = NOTHING;
  if (m_MainImage != other.m_MainImage)
    changes |= MAIN_IMAGE;
  if (m_Layers != other.m_Layers)
    changes |= LAYERS;
  if (m_Segmentation != other.m_Segmentation || m_SegmentationTime != other.m_SegmentationTime)
    changes |= SEGMENTATION;
  if (m_TimePoint != other.m_TimePoint)
    changes |= TIME_POINT;
  if (m_Cursor != other.m_Cursor)
    changes |= CURSOR;
  if (m_Tool != other.m_Tool)
    changes |= TOOL;
  if (m_ActiveLabel != other.m_ActiveLabel)
    changes |= ACTIVE_LABEL;
  return changes;
}

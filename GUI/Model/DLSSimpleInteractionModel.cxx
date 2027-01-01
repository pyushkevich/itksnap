#include "DLSSimpleInteractionModel.h"
#include "GlobalUIModel.h"
#include "IRISApplication.h"
#include "GlobalState.h"
#include "SegmentationUpdateIterator.h"
#include <vector>

Task<DLSSimpleInteractionModel::Outcome> DLSSimpleInteractionModel::DoInteract(Interaction it)
{
  IRISApplication *driver = m_Parent->GetDriver();
  if(!driver->GetSelectedSegmentationLayer())
    throw IRISException("There is no segmentation for the AI brush to work on");
  LabelType label = driver->GetGlobalState()->GetDrawingColorLabel();

  DLSMask result;
  try
    {
    // The server keeps the state. A new session or a new image starts with a
    // clean state, and the generation tells us about that. Otherwise the
    // state is from our last interaction, and if that was for another label,
    // the server has to start over
    m_Backend->Prepare(it.model_id, it.layer, it.view);
    if(m_HaveServerState && m_Backend->GetStateGeneration() == m_ServerGeneration && label != m_ServerLabel)
      m_Backend->Reset();
    m_HaveServerState = false;
    result = m_Backend->Interact(it.prompt);
    }
  catch(AbstractDLSBackend::SessionLostException &)
    {
    // The state went with the session, and we can't put it back, so the next
    // interaction starts a new session with a clean state
    throw IRISException("The deep learning server had ended the session. Please try again.");
    }

  m_HaveServerState = true;
  m_ServerGeneration = m_Backend->GetStateGeneration();
  m_ServerLabel = label;

  co_return this->ApplyResult(result, UndoName(it.prompt.type)) ? APPLIED : NOTHING;
}

bool DLSSimpleInteractionModel::ApplyResult(const DLSMask &result, const char *undo_name)
{
  IRISApplication *driver = m_Parent->GetDriver();
  GlobalState *gs = driver->GetGlobalState();
  LabelImageWrapper *seg = driver->GetSelectedSegmentationLayer();

  // The part of the segmentation the result is about (a slice for a 2D model)
  itk::ImageRegion<3> region = result.GetImageRegion();
  if(region.GetNumberOfPixels() == 0 || !seg->GetImage()->GetBufferedRegion().IsInside(region))
    throw IRISException("The deep learning server returned a segmentation that does not match the image");

  // Paint the result with the active label, a row at a time; the rest of the
  // active label is cleared
  SegmentationUpdateIterator it_seg(seg, region, gs->GetDrawingColorLabel(), gs->GetDrawOverFilter());
  size_t nx = region.GetSize(0), x = nx;
  std::vector<unsigned char> row(nx);
  for(; !it_seg.IsAtEnd(); ++it_seg, ++x)
    {
    if(x == nx)
      {
      auto idx = it_seg.GetIndex();
      result.FillRow(idx[1], idx[2], idx[0], nx, row.data());
      x = 0;
      }
    if(row[x])
      it_seg.PaintAsForeground();
    else
      it_seg.PaintAsBackground();
    }

  if(!it_seg.Finalize(undo_name))
    return false;

  driver->RecordCurrentLabelUse();
  driver->InvokeEvent(SegmentationChangeEvent());
  return true;
}

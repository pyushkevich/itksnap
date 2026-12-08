#include "DLSInteractionModel.h"
#include "UndoDataManager.h"
#include "GlobalUIModel.h"
#include "IRISApplication.h"
#include "GlobalState.h"

DLSInteractionModel::Outcome DLSInteractionModel::Interact(const Interaction &it)
{
  if(!m_Backend)
    throw IRISException("The AI brush has no deep learning server to work with");

  // The progress display processes events while the server works, so a new
  // click can come in before the last one is done: it is ignored
  if(m_InteractionInProgress)
    return NOTHING;
  // While the server works, the drawing (which the drawing tool has taken
  // back) is shown in its place. A drawing that paints is shown as it would
  // have been painted, so only the voxels it would change are kept
  struct InProgress
  {
    DLSInteractionModel *model;
    InProgress(DLSInteractionModel *m, const Interaction &it) : model(m)
    {
      model->m_InteractionInProgress = true;
      model->m_Drawing = it.prompt.foreground ? model->PaintableVoxels(it.drawing) : it.drawing;
      model->m_DrawingForeground = it.prompt.foreground;
      model->InvokeEvent(InteractionStateChangeEvent());
    }
    ~InProgress()
    {
      model->m_InteractionInProgress = false;
      model->m_Drawing = DLSMask();
      model->InvokeEvent(InteractionStateChangeEvent());
    }
  } in_progress(this, it);

  return this->DoInteract(it);
}

const DLSMask *DLSInteractionModel::GetDrawingInProgress() const
{
  return m_InteractionInProgress && !m_Drawing.IsEmpty() ? &m_Drawing : nullptr;
}

DLSMask DLSInteractionModel::PaintableVoxels(const DLSMask &drawing) const
{
  LabelImageWrapper *seg = m_Parent ? m_Parent->GetDriver()->GetSelectedSegmentationLayer() : nullptr;
  if(!seg || drawing.IsEmpty())
    return drawing;

  // The voxels that painting with the active label would change: they don't
  // have the label already, and the paint over rule lets it paint over them.
  // Drawings are small, so we look the voxels up one at a time
  GlobalState *gs = m_Parent->GetDriver()->GetGlobalState();
  LabelType active = gs->GetDrawingColorLabel();
  DrawOverFilter draw_over = gs->GetDrawOverFilter();
  auto *labels = seg->GetImage();
  DLSMask paintable(drawing.GetImageRegion());
  drawing.ForEachRun([&](const itk::Index<3> &start, size_t length) {
    itk::Index<3> v = start;
    for(size_t i = 0; i < length; i++, v[0]++)
      {
      LabelType l = labels->GetPixel(v);
      if(l != active && draw_over.CanPaintOver(l))
        paintable.Append(v);
      }
  });
  return paintable;
}

size_t DLSInteractionModel::CaptureLastDrawing(LabelImageWrapper *seg, LabelType label, Interaction &it,
                                               bool committed)
{
  // The drawing may have changed nothing (e.g., a click on voxels that already
  // have the drawing label), in which case no undo point is created and there
  // is nothing to take back
  if(!committed && !seg->StoreUndoPoint("Temporary undo point"))
    return 0;

  // Undo the drawing; its commit stays in the undo manager (for redo), so we
  // can still see what it changed
  seg->Undo();
  const auto &commit = seg->GetUndoManager()->PeekCommit(seg->GetUndoManager()->GetNumberOfCommits() - 1);

  // The voxels the drawing changed
  SmartPtr<LabelImageWrapper> w_delta = LabelImageWrapper::New();
  w_delta->InitializeToWrapper(seg, (LabelType) 0);
  auto *img_delta = const_cast<LabelImageWrapper::ImageType *>(w_delta->GetImage());
  auto counts = seg->GenerateImageForRedo(commit, img_delta, label);

  it.prompt.mask = DLSMask::FromRLE(img_delta);
  it.drawing = it.prompt.mask;
  it.prompt.foreground = counts.n_background <= counts.n_foreground;
  return commit.GetDeltas().size();
}

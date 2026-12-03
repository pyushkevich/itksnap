#include "DLSInteractionModel.h"
#include "UndoDataManager.h"

DLSInteractionModel::Outcome DLSInteractionModel::Interact(const Interaction &it)
{
  if(!m_Backend)
    throw IRISException("The AI brush has no deep learning server to work with");

  // The progress display processes events while the server works, so a new
  // click can come in before the last one is done: it is ignored
  if(m_InteractionInProgress)
    return NOTHING;
  // While the server works, the drawing (which the drawing tool has taken
  // back) is shown in its place
  struct InProgress
  {
    DLSInteractionModel *model;
    InProgress(DLSInteractionModel *m, const Interaction &it) : model(m)
    {
      model->m_InteractionInProgress = true;
      model->m_Drawing = it.drawing;
      model->m_DrawingForeground = it.foreground;
      model->InvokeEvent(InteractionStateChangeEvent());
    }
    ~InProgress()
    {
      model->m_InteractionInProgress = false;
      model->m_Drawing = DLSMask();
      model->InvokeEvent(InteractionStateChangeEvent());
    }
  } in_progress(this, it);

  m_Backend->SetContext(it.model_id, it.layer);
  return this->DoInteract(it);
}

const DLSMask *DLSInteractionModel::GetDrawingInProgress() const
{
  return m_InteractionInProgress && !m_Drawing.IsEmpty() ? &m_Drawing : nullptr;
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

  it.mask = DLSMask::FromRLE(img_delta);
  it.drawing = it.mask;
  it.foreground = counts.n_background <= counts.n_foreground;
  return commit.GetDeltas().size();
}

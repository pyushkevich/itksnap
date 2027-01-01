#include "DLSInteractionModel.h"
#include "GlobalUIModel.h"
#include "IRISApplication.h"
#include "GlobalState.h"
#include "ColorLabelTable.h"
#include "DisplayMappingPolicy.h"
#include "UserRequestQueue.h"

DLSInteractionModel::Outcome DLSInteractionModel::Interact(const Interaction &it)
{
  if(!m_Backend)
    throw IRISException("The AI brush has no deep learning server to work with");

  // The progress display processes events while the server works, so a new
  // click can come in before the last one is done: it is ignored
  if(m_InteractionInProgress)
    return NOTHING;

  m_LastOutcome = WAITING;
  m_Parent->GetUserRequestQueue()->Run(this->RunInteraction(it));
  return m_LastOutcome;
}

Task<> DLSInteractionModel::RunInteraction(Interaction it)
{
  // While the user is asked and the server works, what was drawn is shown (the drawing tools don't
  // paint it), until the result comes in or the interaction fails
  struct InProgress
  {
    DLSInteractionModel *model;
    InProgress(DLSInteractionModel *m, const Interaction &it) : model(m)
    {
      model->m_InteractionInProgress = true;
      model->SetDrawingInProgress(it.drawing, it.prompt.foreground, it.view);
    }
    ~InProgress()
    {
      model->m_InteractionInProgress = false;
      model->SetDrawingInProgress(DLSMask(), true, model->m_DrawingView);
    }
  } in_progress(this, it);

  m_LastOutcome = co_await this->DoInteract(it);
}

void DLSInteractionModel::SetDrawingInProgress(const DLSMask &drawing, bool foreground, unsigned int view)
{
  // A drawing that paints is shown as it would look painted, so only the
  // voxels it would change are kept
  m_Drawing = foreground ? this->PaintableVoxels(drawing) : drawing;
  m_DrawingForeground = foreground;
  m_DrawingView = view;
  this->InvokeEvent(InteractionStateChangeEvent());
}

const DLSMask *DLSInteractionModel::GetDrawingInProgress() const
{
  return m_Drawing.IsEmpty() ? nullptr : &m_Drawing;
}

const char *DLSInteractionModel::UndoName(AbstractDLSBackend::Prompt::Type type)
{
  switch(type)
    {
    case AbstractDLSBackend::Prompt::POINT: return "Deep learning point interaction";
    case AbstractDLSBackend::Prompt::SCRIBBLE: return "Deep learning scribble interaction";
    case AbstractDLSBackend::Prompt::LASSO: return "Deep learning lasso interaction";
    }
  return "Deep learning interaction";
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
  PaintOverRule draw_over(gs->GetDrawOverFilter(), seg->GetDisplayMapping()->GetLabelColorTable());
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


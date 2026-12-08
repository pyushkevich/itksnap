#ifndef DLSINTERACTIONMODEL_H
#define DLSINTERACTIONMODEL_H

#include "AbstractModel.h"
#include "AbstractDLSBackend.h"
#include "LabelImageWrapper.h"

class GlobalUIModel;
class ImageWrapperBase;

/**
  The interactions of the AI brush and the AI lasso with a deep learning
  model: a click, scribble or lasso goes in, and the model's result is applied
  to the segmentation, with an undo point. The drawing tools build an
  Interaction from what the user drew and hand it to the interaction model
  for the deep learning model in use (GlobalUIModel::GetDLSInteractionModel),
  so they work the same way with every model:

  - DLSObjectInteractionModel: 3D models that can restore their state. The
    brush works with objects, and each result only changes its own object.
  - DLSSimpleInteractionModel: other models (2D models like SAM2). Each result
    replaces the voxels of the active label, as the AI brush always did.

  The subclasses implement DoInteract(); Interact() takes care of what they
  have in common.
  */
class DLSInteractionModel : public AbstractModel
{
public:
  irisITKAbstractObjectMacro(DLSInteractionModel, AbstractModel)

  virtual void SetParentModel(GlobalUIModel *parent) { m_Parent = parent; }

  irisGetSetMacro(Backend, AbstractDLSBackend *)

  /**
    A click, scribble or lasso made with the AI brush or lasso, on the grid of
    the active segmentation. This is the prompt for the deep learning model,
    along with what the interaction models need to know about how it was made
    */
  struct Interaction
  {
    // The deep learning model, the image it segments, and the slice view the
    // interaction was made in (2D models segment that slice)
    std::string model_id;
    ImageWrapperBase *layer = nullptr;
    int axis = 0;

    // The prompt, as it is sent to the server
    AbstractDLSBackend::Prompt prompt;

    // What was drawn, which is shown while the server works
    DLSMask drawing;

    // The add modifier (Shift): add to the selected object without asking
    bool add = false;
  };

  enum Outcome { NOTHING, SELECTED, APPLIED, CANCELLED };

  /**
    Handle an interaction. Interactions that come in while one is running
    (the progress display processes events while the server works) are
    ignored. Throws if the server fails
    */
  Outcome Interact(const Interaction &it);

  /** Whether an interaction is running (waiting for the server) */
  bool IsInteractionInProgress() const { return m_InteractionInProgress; }

  /**
    What was drawn for the interaction that is running (the drawing tool has
    already taken it back, see CaptureLastDrawing), so that it can be shown
    until the result comes in; nullptr if no interaction is running or it
    has no drawing. For a drawing that paints, these are only the voxels that
    painting would change, so that it can be shown the way it would look
    painted (see PaintableVoxels)
    */
  const DLSMask *GetDrawingInProgress() const;

  /** Whether the drawing in progress paints (true) or erases */
  bool IsDrawingInProgressForeground() const { return m_DrawingForeground; }

  /** Fired when an interaction starts and when it ends */
  itkEventMacro(InteractionStateChangeEvent, IRISEvent)
  FIRES(InteractionStateChangeEvent)

  /** Whether the brush works with objects, which can be picked (Ctrl/Cmd+click)
      and deselected (Esc) */
  virtual bool UsesObjects() const { return false; }

  /** Deselect the selected object (Esc) */
  virtual void Deselect() {}

  /**
    Take back the drawing just made with a drawing tool, and put it in an
    interaction as a mask (the voxels it changed), with foreground set by
    whether it mostly painted the active label or mostly erased. The mask is
    also kept as the interaction's drawing. Returns the
    number of parts in the drawing's undo commit: 0 if it changed nothing,
    1 for a click.

    The paintbrush leaves its drawing in the undo staging area, and we commit
    it here. The polygon tool commits its drawing itself (committed = true),
    and must only call this if the drawing changed something
    */
  static size_t CaptureLastDrawing(LabelImageWrapper *seg, LabelType label, Interaction &it,
                                   bool committed = false);

protected:
  DLSInteractionModel() {}
  virtual ~DLSInteractionModel() {}

  virtual Outcome DoInteract(const Interaction &it) = 0;

  /**
    The voxels of a drawing that painting with the active label would change:
    those that don't have the active label already, and that the paint over
    rule lets it paint over
    */
  DLSMask PaintableVoxels(const DLSMask &drawing) const;

  GlobalUIModel *m_Parent = nullptr;
  AbstractDLSBackend *m_Backend = nullptr;

  // An interaction is running (see Interact), and what was drawn for it
  bool m_InteractionInProgress = false;
  DLSMask m_Drawing;
  bool m_DrawingForeground = true;
};

#endif // DLSINTERACTIONMODEL_H

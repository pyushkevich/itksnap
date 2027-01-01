#ifndef DLSINTERACTIONMODEL_H
#define DLSINTERACTIONMODEL_H

#include "AbstractModel.h"
#include "AbstractDLSBackend.h"
#include "Task.h"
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

  /** The parent model, through which we get to the segmentation, the active
      label and the paint over rule */
  virtual void SetParentModel(GlobalUIModel *parent) { m_Parent = parent; }

  /** The server that the prompts are sent to. This is the deep learning
      segmentation model, or a fake server in the tests */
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
    int view = 0;

    // The prompt, as it is sent to the server
    AbstractDLSBackend::Prompt prompt;

    // What was drawn, which is shown while the server works
    DLSMask drawing;

    // The add modifier (Shift): add to the selected object without asking
    bool add = false;
  };

  /** What an interaction did: nothing, selected an object without running
      the model, applied a result to the segmentation, was cancelled by the
      user, or is waiting for the user to answer a question */
  enum Outcome { NOTHING, SELECTED, APPLIED, CANCELLED, WAITING };

  /**
    Handle an interaction. Interactions that come in while one is running
    (the progress display processes events while the server works) are
    ignored. Throws if the server fails.

    If the user has to be asked something first (see UserRequestQueue), this
    returns WAITING, and the interaction goes on when there is an answer. If
    the server fails then, it is the call that gives the answer that throws
    */
  Outcome Interact(const Interaction &it);

  /** Whether an interaction is running (waiting for the server) */
  bool IsInteractionInProgress() const { return m_InteractionInProgress; }

  /**
    The AI brush and lasso don't paint the segmentation as the user draws,
    since the deep learning model's result is what gets painted. Instead,
    what is being drawn is shown with this: the brush sets it as the stroke
    grows, and Interact() sets it while the server works, until the result
    comes in. For a drawing that paints, only the voxels painting would change
    are kept (see PaintableVoxels), so that it can be shown the way it would
    look painted. An empty drawing shows nothing.

    The drawing is only shown in the slice view it is drawn in (given by its
    index): in the other views, it would only be a thin cross-section
    */
  void SetDrawingInProgress(const DLSMask &drawing, bool foreground, unsigned int view);

  /** What is being drawn (see SetDrawingInProgress), or nullptr */
  const DLSMask *GetDrawingInProgress() const;

  /** The slice view the drawing in progress is drawn in (also after it is
      cleared, so that view knows to take it away) */
  unsigned int GetDrawingView() const { return m_DrawingView; }

  /** Whether the drawing in progress paints (true) or erases */
  bool IsDrawingInProgressForeground() const { return m_DrawingForeground; }

  /** Fired when an interaction starts and when it ends, and when the drawing
      in progress changes */
  itkEventMacro(InteractionStateChangeEvent, IRISEvent)
  FIRES(InteractionStateChangeEvent)

  /** Whether the brush works with objects, which can be picked (Ctrl/Cmd+click)
      and deselected (Esc) */
  virtual bool UsesObjects() const { return false; }

  /** Deselect the selected object (Esc) */
  virtual void Deselect() {}

  /** Select the object at a voxel (Ctrl/Cmd+click). Returns false if nothing
      was selected, which is always so when the brush doesn't work with
      objects (see DLSObjectInteractionModel::Pick) */
  virtual bool Pick(const Vector3i &) { return false; }

protected:
  DLSInteractionModel() {}
  virtual ~DLSInteractionModel() {}

  /** What each kind of model does with an interaction. This is called by
      Interact(), which makes sure only one interaction runs at a time */
  virtual Task<Outcome> DoInteract(Interaction it) = 0;

  /**
    The voxels of a drawing that painting with the active label would change:
    those that don't have the active label already, and that the paint over
    rule lets it paint over
    */
  DLSMask PaintableVoxels(const DLSMask &drawing) const;

  /** The name of the undo point of an interaction, by the kind of its prompt */
  static const char *UndoName(AbstractDLSBackend::Prompt::Type type);

  // The parent model and the server (see SetParentModel and SetBackend)
  GlobalUIModel *m_Parent = nullptr;
  AbstractDLSBackend *m_Backend = nullptr;

  // The interaction, with what we do before and after each one
  Task<> RunInteraction(Interaction it);

  // An interaction is running (see Interact), how the last one ended, and what
  // is being drawn
  bool m_InteractionInProgress = false;
  Outcome m_LastOutcome = NOTHING;
  DLSMask m_Drawing;
  bool m_DrawingForeground = true;
  unsigned int m_DrawingView = 0;
};

#endif // DLSINTERACTIONMODEL_H

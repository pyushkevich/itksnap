#ifndef DLSOBJECTINTERACTIONMODEL_H
#define DLSOBJECTINTERACTIONMODEL_H

#include "DLSInteractionModel.h"
#include "LabelImageWrapper.h"
#include "RLEImage.h"
#include <map>
#include <memory>
#include <unordered_map>

class DLSObjectInteractionModel;

/**
  An object made with the AI brush: what the deep learning model builds
  between two resets. It owns the voxels whose object id is its id (while
  they have its label), and keeps its history, so that the server can be put
  back to any of its states.
  */
struct DLSObject
{
  typedef LabelImageWrapper::ObjectIdType ObjectIdType;

  /** A prompt as it is kept in the history */
  struct Prompt
  {
    AbstractDLSBackend::Prompt::Type type = AbstractDLSBackend::Prompt::POINT;
    Vector3i point;
    DLSMask mask;
    bool foreground = true;
  };

  /** A step: a prompt (or a manual edit), the server's mask after it, and
      the voxels the object owned after it */
  struct Step
  {
    bool has_prompt = false;
    Prompt prompt;
    DLSMask server, owned;
  };

  ObjectIdType id = 0;
  LabelType label = 0;
  unsigned long layer_id = 0;
  unsigned int time_point = 0;

  // The voxels the object started from (a selected region), maybe none.
  // They are given the object's id with the first step, so that undoing that
  // step takes it away again
  DLSMask start;

  // The steps; those after k are there for redo
  std::vector<Step> steps;
  unsigned int k = 0;

  // What each voxel the object took was before, by offset (not there: the
  // clear label and no object). Entries are kept, so they stay right through
  // undo and redo
  std::unordered_map<size_t, std::pair<LabelType, ObjectIdType>> under;

  // The region where the object's voxels can be
  itk::ImageRegion<3> extent;

  /** The voxels the object should own now, by its history */
  const DLSMask &Expected() const { return k > 0 ? steps[k - 1].owned : start; }

  /** Add a step after step k, dropping the steps that could have been redone */
  void AddStep(const Step &step);

  /** Whether the starting voxels have the object's id (or there are none) */
  bool IsClaimed() const { return k > 0 || start.IsEmpty(); }
};

/**
  Asks the user whether an include interaction that touches no object adds
  to the selected object or starts a new one. Implemented in Qt as a popup
  next to where the interaction was made (its point, in the slice view given
  by its axis)
  */
class DLSObjectChoiceDelegate
{
public:
  enum Choice { ADD, NEW, CANCEL };
  virtual ~DLSObjectChoiceDelegate() {}
  virtual Choice AskAddOrNew(DLSObjectInteractionModel *model,
                             const DLSInteractionModel::Interaction &it) = 0;
};

/**
  The AI brush's interactions with objects (#217). The deep learning model
  segments one object at a time; this model decides which object each click,
  scribble or lasso is about, keeps the objects and their history, applies
  the model's results so that they only change their own object, and keeps
  the server in step with the client, through undo and redo too.

  - A click on an object of the active label selects it; a click with the
    pick modifier (Ctrl/Cmd) selects an object of any label and makes its
    label active. Selecting doesn't run the model.
  - An include interaction that touches the selected object adds to it. A
    scribble or lasso that starts on another object of the active label
    selects that object and extends it. One that touches no object of the
    active label starts a new object, or if an object is selected, asks
    whether to add to it or start a new one (the add modifier, Shift, adds
    without asking). Exclude interactions act on the selected object.
  - A result only changes its own object's voxels: it adds the voxels it may
    paint (by the paint over rule) except those that already have its label
    (so objects never merge), and gives back the ones it drops.
  - Before each interaction, a manual edit of the selected object becomes a
    step of its own, and the server is put back to the object's state if it
    doesn't have it (AbstractDLSBackend::RestoreState).
  - Each step's undo point has a payload with the object id changes and the
    selection before and after, so undo and redo bring back the selected
    object at its step (and its label).
  */
class DLSObjectInteractionModel : public DLSInteractionModel
{
public:
  irisITKObjectMacro(DLSObjectInteractionModel, DLSInteractionModel)

  typedef LabelImageWrapper::ObjectIdType ObjectIdType;

  /** Fired when the selected object, or its voxels, change */
  itkEventMacro(SelectionChangeEvent, IRISEvent)
  FIRES(SelectionChangeEvent)

  void SetParentModel(GlobalUIModel *parent) override;

  irisGetSetMacro(ChoiceDelegate, DLSObjectChoiceDelegate *)

  bool UsesObjects() const override { return true; }

  /**
    Whether a drawing tool works with the objects now: the AI brush, or the
    AI lasso, with a model that uses objects. The selected object is only
    shown then
    */
  bool IsActive();

  /** Why the last interaction did what it did (for logs and tests) */
  irisGetMacro(LastReason, std::string)

  /** The selected object, or nullptr */
  DLSObject *GetSelectedObject() const { return m_Selected; }

  /** Deselect (Esc) */
  void Deselect() override;

  /** The voxels of the selected object, or nullptr */
  const DLSMask *GetSelectedMask();

  /** A region that a click would select */
  struct Region
  {
    DLSMask mask;
    LabelType label = 0;
    ObjectIdType object_id = 0;  // 0: a connected region not made by the AI brush
  };

  /**
    What a click at a voxel would select: the object made by the AI brush
    there (all of it), or the connected region of its label among voxels of no
    object; nullptr on the clear label, the selected object, or (unless
    any_label) another label than the active one
    */
  const Region *GetSelectableAt(const Vector3i &voxel, bool any_label);

  /** Forget all objects (e.g., when the segmentation is replaced) */
  void ForgetObjects();

  /** The selection, as the undo payloads keep it */
  struct SelectionState
  {
    ObjectIdType id = 0;
    unsigned int k = 0;
  };

  /** Called by the undo payloads */
  void RestoreSelection(const SelectionState &state);

protected:
  DLSObjectInteractionModel();
  virtual ~DLSObjectInteractionModel() {}

  Outcome DoInteract(const Interaction &it) override;

  enum Decision { ADD, NEW, DONE };
  Decision Decide(const Interaction &it);
  void Select(const Region &region);
  DLSObject *NewObject(const DLSMask &start);
  SelectionState CurrentSelection() const;
  void CheckObjectsAreCurrent();

  // The voxels an object owns now, found within its extent
  DLSMask OwnedVoxels(const DLSObject *obj);

  // Put the server in the object's state, if it isn't
  void SyncServer(DLSObject *obj);

  // Run the prompt and apply the result; returns the voxels changed
  size_t RunPrompt(DLSObject *obj, const Interaction &it, const SelectionState &before);

  // Apply the server's mask to the object, and store the undo point
  size_t ApplyResult(DLSObject *obj, const DLSMask &result, const DLSObject::Step &step,
                     const char *undo_name, const SelectionState &before);

  // Whether the active label may paint over a label (the paint over rule)
  bool CanPaintOver(LabelType old_label) const;

  void OnLabelChange();

  DLSObjectChoiceDelegate *m_ChoiceDelegate = nullptr;

  std::map<ObjectIdType, std::unique_ptr<DLSObject>> m_Objects;
  DLSObject *m_Selected = nullptr;
  ObjectIdType m_NextId = 1;

  // What the server holds: an object at a step, as of a state generation
  struct ServerState
  {
    bool valid = false;
    ObjectIdType id = 0;
    unsigned int k = 0;
    unsigned long generation = 0;
  } m_ServerAt;

  // The layer and time point the objects belong to
  unsigned long m_LayerId = 0;
  unsigned int m_TimePoint = 0;

  // Caches for the display, valid while the segmentation hasn't changed
  Region m_HoverCache;
  bool m_HoverCacheValid = false;
  DLSMask m_SelectedMaskCache;
  bool m_SelectedMaskCacheValid = false;
  itk::ModifiedTimeType m_CacheTime = 0;
  void CheckCaches();

  std::string m_LastReason;

  // The user cancelled the add-or-new question
  bool m_Cancelled = false;

  // Undo is putting back the selection, and with it the active label
  bool m_RestoringSelection = false;
};

#endif // DLSOBJECTINTERACTIONMODEL_H

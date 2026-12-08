#ifndef DLSOBJECTINTERACTIONMODEL_H
#define DLSOBJECTINTERACTIONMODEL_H

#include "DLSInteractionModel.h"
#include "LabelImageWrapper.h"
#include "RLEImage.h"
#include <map>
#include <memory>
#include <vector>

class DLSObjectInteractionModel;

/**
  An object made with the AI brush or lasso. The deep learning model works on
  one object at a time, and an object is whatever the model builds up from the
  user's prompts until it is reset to work on something else (e.g., a single
  lesion).

  Each voxel of the segmentation has an object id (see
  LabelImageWrapper::GetObjectIdImage), and the object owns the voxels that
  have its id, as long as they also still have its label. So if some other
  tool paints over the object's voxels with another label, they simply stop
  belonging to the object, and the other tools don't need to know about
  objects at all.

  The object also keeps its whole history, i.e., the prompts the user made and
  the server's mask after each one. This is what lets us put the server back
  to any earlier state of the object after undo and redo, without asking the
  server to keep track of that itself.
  */
struct DLSObject
{
  typedef LabelImageWrapper::ObjectIdType ObjectIdType;
  typedef AbstractDLSBackend::Prompt Prompt;

  /**
    A voxel that a step took over from another label or another object,
    along with the label and object id it had before. We need this so that if
    the object later lets go of the voxel, it can be given back to whoever had
    it before.
    */
  struct Taken
  {
    size_t offset;
    LabelType label;
    ObjectIdType id;
  };

  /**
    A step in the object's history. Most steps are prompts sent to the server,
    but a step can also be a manual edit: if the user changes the object with
    some other tool between two prompts, the change is recorded as a step of
    its own, so that the server is told about it (see DoInteract).
    */
  struct Step
  {
    // Whether the step was a prompt (false for a manual edit), and the prompt
    bool has_prompt = false;
    Prompt prompt;

    // The server's mask after this step, which is what we send back to the
    // server to restore its state, and the voxels the object owned after this
    // step. The two are usually almost the same, but not always, because the
    // object can't take voxels that belong to other objects, or that the
    // paint over rule protects
    DLSMask server, owned;

    // The voxels this step took that weren't clear, sorted by their offset.
    // Voxels taken from the clear label are not listed, since there is
    // nothing to remember about them
    std::vector<Taken> taken;
  };

  // The object's id, its label, and the segmentation layer and time point it
  // belongs to
  ObjectIdType id = 0;
  LabelType label = 0;
  unsigned long layer_id = 0;
  unsigned int time_point = 0;

  // The voxels the object started from, which may be empty. When the user
  // selects a region of a segmentation that was not made with the AI brush
  // (e.g., one that was loaded from disk), the region becomes the starting
  // point of a new object. The voxels are only given the object's id with the
  // first step, so that undoing that step returns them to the way they were
  DLSMask start;

  // The steps in the object's history. Only the first k steps are in effect.
  // After an undo, k goes down and the remaining steps are kept so that they
  // can be redone
  std::vector<Step> steps;
  unsigned int k = 0;

  // A region that includes every voxel the object has ever owned, so that we
  // don't have to search the whole image to find its voxels
  itk::ImageRegion<3> extent;

  // Copies of this handle are kept by the undo history wherever it refers to
  // the object (see SelectionState). As long as there are copies, undo or redo
  // may select the object again, so it is kept even if it owns no voxels
  std::shared_ptr<int> undo_handle = std::make_shared<int>(0);

  /** The voxels the object should own now, according to its history */
  const DLSMask &Expected() const { return k > 0 ? steps[k - 1].owned : start; }

  /**
    Add a step after the first k steps. Any steps after k that could have been
    redone are dropped, like the redo history in an editor
    */
  void AddStep(const Step &step);

  /**
    Whether the object's starting voxels have been given its id. This happens
    with the first step, and is also true when there are no starting voxels.
    */
  bool IsClaimed() const { return k > 0 || start.IsEmpty(); }

  /**
    The label and object id that a voxel owned by this object had before the
    object took it. This is used to give the voxel back when the object lets go
    of it. The value comes from the last of the first k steps that took the
    voxel, so steps that were undone don't matter. If that step took the voxel
    from the clear label, or the voxel is one of the starting voxels, the
    answer is the clear label and no object.
    */
  std::pair<LabelType, ObjectIdType> Under(const itk::Index<3> &index, size_t offset) const;
};

/**
  When the user makes a prompt that doesn't touch any object of the active
  label while an object is selected, we can't tell whether the prompt is meant
  to extend the selected object or start a new one, so we ask. This delegate
  does the asking, so that the model doesn't need to know about the GUI. In Qt
  it is a small popup next to where the prompt was made, i.e., next to the
  interaction's point in the slice view given by its axis.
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
  This model lets the AI brush and AI lasso work on one object at a time
  (#217). Before this, every result from the deep learning model replaced the
  whole active label, so segmenting a second lesion with the same label could
  change or erase the first one.

  The drawing tools turn each click, scribble or lasso into an Interaction and
  pass it to Interact(). The model then decides which object the interaction
  is about, sends the prompt to the server, and applies the result to that
  object only. It is used for 3D models that can restore their state (see
  GlobalUIModel::GetDLSInteractionModel), and DLSSimpleInteractionModel is
  used for the rest.

  How an interaction is matched to an object:

  - A click on an object of the active label selects that object, without
    running the model. With the pick modifier (Ctrl/Cmd), a click selects an
    object of any label, and its label becomes the active label. The drawing
    tools handle that click by calling Pick() rather than Interact().
  - A click, scribble or lasso that touches the selected object adds to it.
  - A scribble or lasso that starts on another object of the active label
    selects that object, and the prompt goes to it.
  - A prompt that doesn't touch any object of the active label starts a new
    object if nothing is selected. If an object is selected, the user is asked
    whether to add to it or start a new one (see DLSObjectChoiceDelegate),
    unless the add modifier (Shift) is held, in which case we just add.
  - Exclude prompts (right click) always act on the selected object.

  When a result comes back from the server, it only changes the object's own
  voxels. The object takes the voxels in the result that it is allowed to
  paint (by the paint over rule), except those that already have its label,
  since they belong to another object and we don't want objects to merge. The
  voxels it no longer has in the result are given back to whatever had them
  before.

  The server only knows about the object it is working on now. When the user
  goes back to another object, or undoes a step, the server is put back in
  the right state before the next prompt (AbstractDLSBackend::RestoreState).
  Each step is stored as an undo point whose payload holds the changes to the
  object ids and the selection before and after the step, so undo and redo
  bring back the objects and the selected object (and its label) along with
  the segmentation.
  */
class DLSObjectInteractionModel : public DLSInteractionModel
{
public:
  irisITKObjectMacro(DLSObjectInteractionModel, DLSInteractionModel)

  typedef LabelImageWrapper::ObjectIdType ObjectIdType;

  /** Fired when the selected object, or its voxels, change */
  itkEventMacro(SelectionChangeEvent, IRISEvent)
  FIRES(SelectionChangeEvent)

  /** Fired when the region highlighted under the mouse changes (see SetHover) */
  itkEventMacro(HoverChangeEvent, IRISEvent)
  FIRES(HoverChangeEvent)

  void SetParentModel(GlobalUIModel *parent) override;

  /** The delegate that asks the user whether to add or start a new object */
  irisGetSetMacro(ChoiceDelegate, DLSObjectChoiceDelegate *)

  bool UsesObjects() const override { return true; }

  /**
    A short explanation of why the last interaction did what it did, e.g.,
    "stroke touches the selection". This is printed in logs and checked by the
    tests.
    */
  irisGetMacro(LastReason, std::string)

  /**
    The selected object, or nullptr if nothing is selected. Like the other
    getters below, this first updates the model, so that the selection is
    current (e.g., an object of another label than the active one is no longer
    selected)
    */
  DLSObject *GetSelectedObject();

  /** The object with an id, or nullptr if there is no such object (any more) */
  const DLSObject *GetObject(ObjectIdType id) const;

  /** Deselect the selected object (Esc) */
  void Deselect() override;

  /**
    Select the object at a voxel, whatever its label, and make its label the
    active label. This is what Ctrl/Cmd+click does with the AI brush and lasso.
    Like a plain click on an object, it doesn't run the model. If the voxel
    isn't part of an object made with the AI brush, its connected region is
    selected, to start a new object from. Returns false if there is nothing to
    select there, e.g., the voxel is clear or already in the selected object,
    or if an interaction is running.
    */
  bool Pick(const Vector3i &voxel);

  /**
    The voxels of the selected object, or nullptr if nothing is selected. The
    result is cached until the segmentation changes, since it is used every
    time the slice views are drawn.
    */
  const DLSMask *GetSelectedMask();

  /** A part of the segmentation that a click would select */
  struct Region
  {
    DLSMask mask;
    LabelType label = 0;

    // The object, or 0 for a connected region that wasn't made with the AI
    // brush (e.g., part of a segmentation loaded from disk)
    ObjectIdType object_id = 0;
  };

  /**
    What a click at a voxel would select. If the voxel belongs to an object
    made with the AI brush, that's the whole object, even if it's in several
    pieces. Otherwise it's the connected region of the voxel's label, made up
    of voxels that don't belong to any object. Returns nullptr if the voxel is
    clear, belongs to the selected object, or (unless any_label is set) has a
    label other than the active one.

    This is called for hover highlighting as the mouse moves, so the last
    region found is cached, and calls for voxels in the same region are cheap.
    */
  const Region *GetSelectableAt(const Vector3i &voxel, bool any_label);

  /**
    Where the mouse is, so that the region a click would select can be
    highlighted (the hover). The AI brush and lasso call this as the mouse
    moves over a slice view (given by its index), with the voxel under the
    mouse and whether the pick modifier (Ctrl/Cmd) is held, in which case
    objects of any label can be highlighted. HoverChangeEvent is fired when
    what is highlighted changes, rather than every time the mouse moves
    */
  void SetHover(unsigned int view, const Vector3i &voxel, bool pick_modifier);

  /** Nothing is highlighted in a slice view, e.g., the mouse left it or the
      user started drawing there */
  void ClearHover(unsigned int view);

  /**
    The region highlighted in a slice view, i.e., what a click under the mouse
    would select, or nullptr. Nothing is highlighted while an interaction is
    waiting for the server
    */
  const DLSMask *GetHoverMask(unsigned int view);

  /**
    The selection as the undo payloads remember it: the selected object (0 for
    none) and how many of its steps were in effect. It also holds a copy of
    the object's undo handle, so that the object isn't dropped while the undo
    history can still select it
    */
  struct SelectionState
  {
    ObjectIdType id = 0;
    unsigned int k = 0;
    std::shared_ptr<int> handle;
  };

  /**
    Called by the undo payloads to put back the selection after an undo or a
    redo. If the object has a different label than the active one, its label
    becomes active.
    */
  void RestoreSelection(const SelectionState &state);

protected:
  DLSObjectInteractionModel();
  virtual ~DLSObjectInteractionModel() {}

  Outcome DoInteract(const Interaction &it) override;

  /**
    What to do with an interaction: add to the selected object, start a new
    object, or nothing more (e.g., the click only selected an object, or the
    user cancelled). Decide() works this out using the rules in the class
    description, and may change the selection or ask the user along the way.
    */
  enum Decision { ADD, NEW, DONE };
  Decision Decide(const Interaction &it);

  /** Select a region: its object, or a new object that starts from it */
  void Select(const Region &region);

  /**
    Create an object of the active label, starting from some voxels. Objects
    that are of no more use are dropped first (see DropUnusedObjects)
    */
  DLSObject *NewObject(const DLSMask &start);

  /**
    Drop the objects that are of no more use: objects that own no voxels
    (none of their steps are in effect), aren't selected, and that the undo
    history doesn't refer to. Most of these come from clicking on regions
    that were never worked on. Objects that own voxels are never dropped,
    since their ids are in the object id image
    */
  void DropUnusedObjects();

  /** The selection now, as the undo payloads keep it */
  SelectionState CurrentSelection() const;

  /**
    Catch up with changes upstream, which were recorded in the event bucket:
    forget the objects if they no longer match the segmentation, and deselect
    the selected object if it no longer has the active label. This is called
    by Update(), which the public methods call first, and fires no events
    */
  void OnUpdate() override;

  /**
    Forget the objects if they no longer match the segmentation, i.e., the
    selected segmentation layer or time point changed, or its image was
    replaced
    */
  void CheckObjectsAreCurrent();

  /** Forget all the objects, without firing events */
  void ForgetObjects();

  /** The voxels an object owns now, found by searching within its extent */
  DLSMask OwnedVoxels(const DLSObject *obj);

  /**
    Make sure the server is working on the object at its current step. If it
    isn't (another object was worked on since, a step was undone, or the
    server lost its session), the server's state is restored from the
    object's history.
    */
  void SyncServer(DLSObject *obj);

  /**
    Send the interaction's prompt to the server for an object and apply the
    result. Returns the number of voxels whose label changed.
    */
  size_t RunPrompt(DLSObject *obj, const Interaction &it, const SelectionState &before);

  /**
    Apply the server's mask to an object, add a step to its history, and store
    the undo point. Returns the number of voxels whose label changed.
    */
  size_t ApplyResult(DLSObject *obj, const DLSMask &result, const DLSObject::Step &step,
                     const char *undo_name, const SelectionState &before);

  DLSObjectChoiceDelegate *m_ChoiceDelegate = nullptr;

  // All the objects, by id, and the one that is selected. Ids are never
  // reused, so that a new object never gets the id of voxels left over from
  // an old one
  std::map<ObjectIdType, std::unique_ptr<DLSObject>> m_Objects;
  DLSObject *m_Selected = nullptr;
  ObjectIdType m_NextId = 1;

  // What we think the server is working on: an object at a step. The server's
  // state generation is stored too, since it changes when the server may have
  // lost the state (e.g., a new session), and then we need to restore it
  struct ServerState
  {
    bool valid = false;
    ObjectIdType id = 0;
    unsigned int k = 0;
    unsigned long generation = 0;
  } m_ServerAt;

  // Cached results of GetSelectableAt and GetSelectedMask, which the display
  // asks for all the time. They are cleared whenever the segmentation or the
  // object ids change (see CheckCaches)
  Region m_HoverCache;
  bool m_HoverCacheValid = false;
  DLSMask m_SelectedMaskCache;
  bool m_SelectedMaskCacheValid = false;
  itk::ModifiedTimeType m_CacheTime = 0;
  void CheckCaches();

  std::string m_LastReason;

  // Set when the user cancelled the add-or-new question
  bool m_Cancelled = false;

  // Where the mouse is (see SetHover)
  bool m_HoverOn = false;
  unsigned int m_HoverView = 0;
  Vector3i m_HoverVoxel;
  bool m_HoverPick = false;

  // What was highlighted the last time we looked, so that we can tell when it
  // changes: the slice view, and the region's label, object, size and box
  // (nothing highlighted is all zeros)
  struct HoverSummary
  {
    unsigned int view = 0;
    LabelType label = 0;
    ObjectIdType object_id = 0;
    size_t count = 0;
    itk::ImageRegion<3> box;
    bool operator!=(const HoverSummary &o) const
    {
      return view != o.view || label != o.label || object_id != o.object_id || count != o.count || box != o.box;
    }
  } m_LastHover;

  // Fire HoverChangeEvent if what is highlighted changed
  void CheckHoverChange();
};

#endif // DLSOBJECTINTERACTIONMODEL_H

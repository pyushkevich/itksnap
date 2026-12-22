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
  lesion). The objects are kept by DLSObjectInteractionModel, which decides
  which object each prompt is for.

  The object itself doesn't store which voxels belong to it. That is stored in
  the segmentation: next to its label image, the segmentation layer keeps an
  image of object ids (see LabelImageWrapper::GetObjectIdImage), which is 0
  for voxels that aren't part of any object. A voxel belongs to the object if
  it has the object's id and still has the object's label, and these are what
  we call the object's voxels below. If some other tool paints over the object
  with another label, those voxels simply stop belonging to the object, so the
  other tools don't need to know about objects at all.

  What the object does store is its history. Each time the user makes a
  prompt, the prompt is sent to the server, the mask the server returns is
  applied to the segmentation, and a step is added to the object's history.
  Each step holds:

  - the prompt (a step can also record a manual edit, and then it has none),
  - the mask the server returned,
  - the object's voxels after the step. These can differ from the server's
    mask, because the object can't take voxels that belong to other objects,
    or that the paint over rule protects,
  - the voxels the step covered, and what was under them (see below).

  Steps are undone and redone along with the rest of the segmentation, so the
  object also keeps a count k of the steps in effect. Undoing one of the
  object's steps makes k one smaller, and redoing it makes k one larger. The
  steps after the first k are kept in case they are redone, and are dropped
  when a new step is added. The history is what lets us put the server back to
  any earlier state of the object after undo and redo, by sending it the mask
  and the prompts of the first k steps, without asking the server to keep
  track of that itself.

  An object can also start from a region of the segmentation that wasn't made
  with the AI brush (e.g., one loaded from disk), when the user clicks on that
  region. These starting voxels are stored in the object as a mask. They don't
  belong to any object in the segmentation (they don't have the id of an
  object of their label), and until the object's first step, they are what is
  shown as the selected object. The first step treats them as if they
  were the object's voxels: those in the server's mask are given the object's
  id, and the rest are cleared. Undoing the first step sets their ids back to
  0 and puts back the labels of those that were cleared.

  It helps to think of the object as a layer of paint on top of the
  segmentation. When a step adds a voxel to the object, we say that the step
  covers the voxel, and the step remembers what was under it, i.e., the label
  and object id the voxel had before. If a later result from the server leaves
  the voxel out, the voxel is uncovered, and goes back to what was under it.
  So if a lesion grows into the liver and then shrinks again, the liver gets
  its voxels back, rather than being left with a hole. Voxels that were clear
  when they were covered, and the starting voxels, become clear again when
  uncovered.

  A voxel can be covered more than once (e.g., covered in step 2, uncovered in
  step 3 and covered again in step 5), and what was under it may be different
  each time. When the voxel is uncovered, what counts is the last of the first
  k steps that covered it.
  */
struct DLSObject
{
  // Object ids are those of the object id image, and prompts are those sent
  // to the server
  typedef LabelImageWrapper::ObjectIdType ObjectIdType;
  typedef AbstractDLSBackend::Prompt Prompt;

  /**
    A run of voxels along x that a step covered, and what was under them. The
    voxels of a run all had the same label and object id before the step.
    */
  struct Covered
  {
    itk::Index<3> start;
    size_t length;
    LabelType label;
    ObjectIdType id;
  };

  /**
    A step in the object's history. Most steps are prompts sent to the server,
    but a step can also record a manual edit: if the user changes the object
    with some other tool between two prompts (e.g., erases part of it with the
    paintbrush), the change is added as a step of its own before the next
    prompt, so that the server is told about it (see DoInteract). For such a
    step, the server's mask and the object's voxels are both the object's
    voxels as the user left them.
    */
  struct Step
  {
    // Whether the step was a prompt (false for a manual edit), and the prompt
    bool has_prompt = false;
    Prompt prompt;

    // The mask the server returned for this step, which is what we send back
    // to the server to restore its state, and the object's voxels after this
    // step
    DLSMask server, voxels;

    // The runs of voxels this step covered, in the order of the image (x
    // fastest). Voxels that were clear when they were covered are left out,
    // since there is nothing to remember about them
    std::vector<Covered> covered;
  };

  // The object's id, its label, and the segmentation layer and time point it
  // belongs to
  ObjectIdType id = 0;
  LabelType label = 0;
  unsigned long layer_id = 0;
  unsigned int time_point = 0;

  // The starting voxels, if the object was started from a region of the
  // segmentation. Empty for an object started with a prompt
  DLSMask start;

  // The steps in the object's history, and the number k of them in effect
  std::vector<Step> steps;
  unsigned int k = 0;

  // A region that includes the starting voxels, and the object's voxels after
  // each of its steps (also those that were undone), so that we don't have to
  // search the whole image to find the object's voxels
  itk::ImageRegion<3> extent;

  // Copies of this handle are kept by the undo history wherever it refers to
  // the object (see SelectionState). As long as there are copies, undo or redo
  // may select the object again, so it is kept even if it has no voxels
  std::shared_ptr<int> undo_handle = std::make_shared<int>(0);

  /**
    The object's voxels after the first k steps, according to its history, or
    the starting voxels if no steps are in effect. These are also its voxels in
    the segmentation, unless the user edited the object with other tools since
    (see DLSObjectInteractionModel::VoxelsInImage)
    */
  const DLSMask &VoxelsInHistory() const { return k > 0 ? steps[k - 1].voxels : start; }

  /**
    Add a step after the first k steps. Any steps after k that could have been
    redone are dropped, like the redo history in an editor
    */
  void AddStep(const Step &step);

  /** A stretch of a row, from x0 up to (but not including) x1, that goes back
      to a label and an object id when it is uncovered */
  struct Uncovered
  {
    itk::IndexValueType x0, x1;
    LabelType label;
    ObjectIdType id;
  };

  /**
    What the voxels of a stretch of row (y, z), from x0 up to x1, go back to
    when they are uncovered. The voxels must be the object's voxels after the
    first k steps. For each voxel, this is what was under it when it was last
    covered by one of the first k steps, so steps that were undone don't
    matter. The answer is in stretches, in order along x.
    */
  std::vector<Uncovered> UncoverRow(itk::IndexValueType y, itk::IndexValueType z,
                                    itk::IndexValueType x0, itk::IndexValueType x1) const;
};

/**
  When the user makes a prompt that doesn't touch any object of the active
  label while an object is selected, we can't tell whether the prompt is meant
  to extend the selected object or start a new one, so we ask. This delegate
  does the asking, so that the model doesn't need to know about the GUI. In Qt
  it is a small popup next to where the prompt was made, i.e., next to the
  interaction's point in its slice view.
  */
class DLSObjectChoiceDelegate
{
public:
  /** Add to the selected object, start a new one, or drop the interaction */
  enum Choice { ADD, NEW, CANCEL };
  virtual ~DLSObjectChoiceDelegate() {}

  /** Ask the user. The model waits for the answer, and the interaction tells
      where it was made, so that the question can be shown next to it */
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

  When a result comes back from the server, it is applied to the object as a
  new step (see DLSObject). The step covers the voxels in the result that the
  object is allowed to paint by the paint over rule, except those that already
  have the object's label. Those belong to another object, and we don't want
  objects to merge. The object's voxels that the result leaves out are
  uncovered, i.e., they go back to whatever was under them.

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

  // The ids of the objects (see LabelImageWrapper::GetObjectIdImage)
  typedef LabelImageWrapper::ObjectIdType ObjectIdType;

  /** Fired when the selected object, or its voxels, change */
  itkEventMacro(SelectionChangeEvent, IRISEvent)
  FIRES(SelectionChangeEvent)

  /** Fired when the region highlighted under the mouse changes (see SetHover) */
  itkEventMacro(HoverChangeEvent, IRISEvent)
  FIRES(HoverChangeEvent)

  /** The model also listens to the changes that can make the objects or the
      selection out of date (see OnUpdate) */
  void SetParentModel(GlobalUIModel *parent) override;

  /** The delegate that asks the user whether to add or start a new object */
  irisGetSetMacro(ChoiceDelegate, DLSObjectChoiceDelegate *)

  /** This is the model that works with objects */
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
  bool Pick(const Vector3i &voxel) override;

  /**
    The voxels of the selected object, or nullptr if nothing is selected. The
    result is cached until the segmentation changes, since it is used every
    time the slice views are drawn.
    */
  const DLSMask *GetSelectedMask();

  /** A part of the segmentation that a click would select */
  struct Region
  {
    // Its voxels, and the label they all have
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
    // The object, the number of its steps in effect, and its undo handle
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

  /**
    A number that changes each time the objects are forgotten. The undo
    payloads remember it from when they were made, so that they do nothing
    once their objects, and the object ids, are gone
    */
  irisGetMacro(ObjectGeneration, unsigned long)

protected:
  DLSObjectInteractionModel();
  virtual ~DLSObjectInteractionModel() {}

  /** Decide which object the interaction is for (see Decide), and run its
      prompt on that object. Edits made to the object with other tools since
      its last step are added to its history first */
  Outcome DoInteract(const Interaction &it) override;

  /**
    What to do with an interaction: send its prompt to the server, for the
    selected object (ADD) or for a new one (NEW), or nothing more, because the
    click only selected an object (ONLY_SELECTED), there was nothing to do
    (NOTHING_TO_DO), or the user cancelled (USER_CANCELLED). Decide() works
    this out using the rules in the class description, and may change the
    selection or ask the user along the way.
    */
  enum Decision { ADD, NEW, ONLY_SELECTED, NOTHING_TO_DO, USER_CANCELLED };
  Decision Decide(const Interaction &it);

  /** Record why a decision was made (see GetLastReason), and return it */
  Decision Because(Decision decision, const char *reason);

  /**
    Select a region: its object, or a new object that starts from it. The
    region is copied, since it usually lives in the cache of GetSelectableAt,
    which may be filled again by anyone listening to the events fired here
    */
  void Select(Region region);

  /**
    Create an object of the active label, starting from some voxels. Objects
    that are of no more use are dropped first (see DropUnusedObjects)
    */
  DLSObject *NewObject(const DLSMask &start);

  /**
    Drop the objects that are of no more use: objects that have none of their
    steps in effect, aren't selected, and that the undo history doesn't refer
    to. Most of these come from clicking on regions that were never worked on.
    Objects with steps in effect are never dropped, since their ids are in the
    object id image
    */
  void DropUnusedObjects();

  /** The selection now, as the undo payloads keep it, and what it is when an
      object is selected at its current step */
  SelectionState CurrentSelection() const;
  static SelectionState SelectionOf(const DLSObject *obj);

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

  /** Forget all the objects and drop their ids from the segmentation,
      without firing events */
  void ForgetObjects();

  /**
    The object's voxels as they are in the segmentation now, found by
    searching within its extent. These can differ from the object's
    VoxelsInHistory() if the user edited the object with other tools since its
    last step
    */
  DLSMask VoxelsInImage(const DLSObject *obj);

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
    Apply the server's mask to an object as a new step (see DLSObject), and
    store the undo point. The step covers the voxels in the result that the
    paint over rule lets it paint, except those that already have the
    object's label (they are the object's own, or another object's, and
    objects never merge), and uncovers the object's voxels that the result
    leaves out. Returns the number of voxels whose label changed.
    */
  size_t ApplyResult(DLSObject *obj, const DLSMask &result, const DLSObject::Step &step,
                     const char *undo_name, const SelectionState &before);

  // Asks the add or new question. If there is none, we just add
  DLSObjectChoiceDelegate *m_ChoiceDelegate = nullptr;

  // All the objects, by id, and the one that is selected. Ids are never
  // reused. The object generation changes when the objects are forgotten
  // (see GetObjectGeneration)
  std::map<ObjectIdType, std::unique_ptr<DLSObject>> m_Objects;
  DLSObject *m_Selected = nullptr;
  ObjectIdType m_NextId = 1;
  unsigned long m_ObjectGeneration = 0;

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

  // The server now has the object at its current step
  void ServerIsAt(const DLSObject *obj);

  // Cached results of GetSelectableAt and GetSelectedMask, which the display
  // asks for all the time. Nobody has to clear them: CheckCaches does, when
  // the labels or the object ids have been modified or the objects forgotten
  // since they were filled, and the selected mask also remembers which
  // object and step it is of
  Region m_HoverCache;
  bool m_HoverCacheValid = false;
  DLSMask m_SelectedMaskCache;
  bool m_SelectedMaskCacheValid = false;
  ObjectIdType m_SelectedMaskCacheId = 0;
  unsigned int m_SelectedMaskCacheStep = 0;
  itk::ModifiedTimeType m_CacheTime = 0;
  unsigned long m_CacheGeneration = 0;
  void CheckCaches();

  // Why the last interaction did what it did (see GetLastReason)
  std::string m_LastReason;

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

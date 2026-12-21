#include "DLSObjectInteractionModel.h"
#include "GlobalUIModel.h"
#include "IRISApplication.h"
#include "GenericImageData.h"
#include "LayerIterator.h"
#include "GlobalState.h"
#include "ColorLabelTable.h"
#include "DisplayMappingPolicy.h"
#include "UndoDataManager.h"
#include "SNAPEventListenerCallbacks.h"
#include "RLERowPieces.h"
#include <itkImageRegionConstIteratorWithIndex.h>
#include <algorithm>
#include <tuple>
#include <unordered_map>

// ---------------------------------------------------------------- regions

typedef itk::ImageRegion<3> RegionType;

// A piece of an image row, from x0 up to (but not including) x1 (see
// RLERowPieces). The flood fill below uses the seen flag to mark the pieces it
// has already reached
namespace
{
struct RowSegment
{
  itk::IndexValueType x0, x1;
  bool seen;
};
typedef std::vector<RowSegment> RowSegments;
}

// Find the connected region (6-neighborhood) of a label around a seed voxel,
// using only voxels that don't belong to any object. This is what a click on a
// segmentation that wasn't made with the AI brush selects.
//
// A voxel belongs to an object if it has the object's id and its label, so a
// voxel of the label only belongs to an object if its id is that of an object
// of this label. The owned test tells us that: it is given an object id, and
// returns whether it is the id of an object of this label. Other ids don't
// count: e.g., the voxels of an object that the user painted over with this
// label still have the object's id, but no longer belong to it. The seed must
// not belong to an object.
//
// A large region, like a liver, can have millions of voxels but only thousands
// of runs, so rather than going voxel by voxel, we fill a piece of a row at a
// time, reading the runs of the labels and object ids directly
template <class TOwnedTest>
static DLSMask ConnectedRegion(const LabelImageWrapper::ImageType *labels,
                               const LabelImageWrapper::ObjectIdImageType *ids,
                               const itk::Index<3> &seed, LabelType label, TOwnedTest owned)
{
  RegionType full = labels->GetBufferedRegion();
  itk::IndexValueType y0 = full.GetIndex(1), z0 = full.GetIndex(2);
  itk::IndexValueType ny = full.GetSize(1), nz = full.GetSize(2);

  // The pieces of each row that could be part of the region, by row number
  // (y + ny * z). A row is only read when the fill first gets to it, so only
  // the rows the fill reaches are kept, which for a small region is far fewer
  // than the rows of the image. The map's elements don't move as it grows, so
  // a reference to a row stays good
  std::unordered_map<size_t, RowSegments> rows;
  auto get_row = [&](size_t r) -> RowSegments & {
    auto [it, added] = rows.try_emplace(r);
    if(added)
      {
      itk::IndexValueType y = y0 + r % ny, z = z0 + r / ny;
      auto pieces = RLERowPieces::Find(labels, y, z, [label](LabelType l) { return l == label; });
      if(ids && !pieces.empty())
        pieces = RLERowPieces::Intersect(
          pieces, RLERowPieces::Find(ids, y, z, [&](LabelImageWrapper::ObjectIdType id) { return id == 0 || !owned(id); }));
      for(const auto &p : pieces)
        it->second.push_back({ p.x0, p.x1, false });
      }
    return it->second;
  };

  // We start with the piece that contains the seed. There is none if the seed
  // doesn't have the label or belongs to an object, and then the region is
  // empty
  size_t r_seed = (seed[1] - y0) + ny * (seed[2] - z0);
  RowSegments &seed_row = get_row(r_seed);
  auto it = std::find_if(seed_row.begin(), seed_row.end(),
                         [&](const RowSegment &s) { return s.x1 > seed[0]; });
  if(it == seed_row.end() || it->x0 > seed[0])
    return DLSMask(full);
  it->seen = true;

  // From each piece reached, the fill spreads to the pieces in the rows above,
  // below, in front and behind that overlap it along x
  std::vector<std::pair<size_t, size_t>> stack = { { r_seed, (size_t) (it - seed_row.begin()) } };
  while(!stack.empty())
    {
    auto [r, i] = stack.back();
    stack.pop_back();
    const RowSegment &s = rows[r][i];
    itk::IndexValueType a = s.x0, b = s.x1;
    itk::IndexValueType y = r % ny, z = r / ny;
    for(auto [dy, dz] : { std::pair(-1, 0), std::pair(1, 0), std::pair(0, -1), std::pair(0, 1) })
      {
      if(y + dy < 0 || y + dy >= ny || z + dz < 0 || z + dz >= nz)
        continue;
      size_t rn = (y + dy) + ny * (z + dz);
      RowSegments &row = get_row(rn);
      for(size_t j = 0; j < row.size() && row[j].x0 < b; j++)
        if(row[j].x1 > a && !row[j].seen)
          {
          row[j].seen = true;
          stack.push_back({ rn, j });
          }
      }
    }

  // The region is made of all the pieces reached. DLSMask needs them added in
  // order, so the rows are sorted first
  std::vector<size_t> rows_used;
  for(const auto &row : rows)
    rows_used.push_back(row.first);
  std::sort(rows_used.begin(), rows_used.end());
  DLSMask mask(full);
  for(size_t r : rows_used)
    for(const RowSegment &s : rows[r])
      if(s.seen)
        mask.AppendRun({{ s.x0, y0 + (itk::IndexValueType) (r % ny), z0 + (itk::IndexValueType) (r / ny) }},
                       s.x1 - s.x0);
  return mask;
}

// ---------------------------------------------------------------- DLSObject

void DLSObject::AddStep(const Step &step)
{
  // Steps after k were undone, and can't be redone after a new step
  steps.resize(k);
  steps.push_back(step);
  k++;
  extent = DLSMask::Union(extent, step.voxels.GetBoundingBox());
}

std::vector<DLSObject::Uncovered> DLSObject::UncoverRow(itk::IndexValueType y, itk::IndexValueType z,
                                                       itk::IndexValueType x0, itk::IndexValueType x1) const
{
  // For each voxel, we go back through the steps to find the last one that
  // covered it, i.e., the last step where the voxel became one of the object's
  // voxels, not having been one before. Only the first k steps are searched,
  // since the others were undone. This is why we can't just keep what was
  // under each voxel for the whole object: after an undo, it might come from a
  // step that is no longer in effect.
  //
  // We do this for the whole stretch at once. At each step, the parts of the
  // stretch that weren't the object's voxels before the step were covered by
  // it, and the rest are looked for in the steps before
  std::vector<Uncovered> out;
  RLERowPieces::Pieces unresolved = { { x0, x1 } };
  for(unsigned int i = k; i > 0 && !unresolved.empty(); i--)
    {
    const DLSMask &before = i > 1 ? steps[i - 2].voxels : start;
    RLERowPieces::Pieces voxels_before;
    if(const auto *row = before.GetRow(y, z))
      voxels_before = RLERowPieces::FindInLine(*row, before.GetBoundingBox().GetIndex(0),
                                               [](unsigned char v) { return v != 0; });
    RLERowPieces::Pieces covered_here = RLERowPieces::Subtract(unresolved, voxels_before);
    unresolved = RLERowPieces::Intersect(unresolved, voxels_before);

    // What was under the voxels is in the runs the step covered, which are in
    // the order of the image. Voxels not in them were clear
    const auto &covered = steps[i - 1].covered;
    for(const auto &p : covered_here)
      {
      // The first run of this row that ends after the start of the piece
      auto it = std::lower_bound(covered.begin(), covered.end(), std::make_tuple(z, y, p.x0),
                                 [](const Covered &t, const auto &key) {
                                   auto end = t.start[0] + (itk::IndexValueType) t.length;
                                   return std::make_tuple(t.start[2], t.start[1], end) <= key;
                                 });
      itk::IndexValueType x = p.x0;
      for(; it != covered.end() && it->start[2] == z && it->start[1] == y && it->start[0] < p.x1; ++it)
        {
        itk::IndexValueType a = std::max(x, it->start[0]);
        itk::IndexValueType b = std::min(p.x1, it->start[0] + (itk::IndexValueType) it->length);
        if(x < a)
          out.push_back({ x, a, 0, 0 });
        out.push_back({ a, b, it->label, it->id });
        x = b;
        }
      if(x < p.x1)
        out.push_back({ x, p.x1, 0, 0 });
      }
    }

  // What is left are starting voxels, which become clear
  for(const auto &p : unresolved)
    out.push_back({ p.x0, p.x1, 0, 0 });

  std::sort(out.begin(), out.end(), [](const Uncovered &a, const Uncovered &b) { return a.x0 < b.x0; });
  return out;
}

// ---------------------------------------------------------------- undo

/**
  Each step of an object is stored as an undo point. The label changes go in
  the undo point's deltas as usual, and this payload carries everything else
  that has to be put back on undo and redo: the changes to the object ids, and
  which object was selected (and at which step) before and after the step.

  The payload only means something while its object is around. When the
  objects are forgotten (e.g., the user went to another time point), their ids
  are dropped too, and the model's object generation changes. Undoing or
  redoing the step after that still changes the labels, but the payload does
  nothing, since there are no object ids or objects to put back.
  */
class DLSObjectPayload : public UndoCommitPayload
{
public:
  typedef DLSObjectInteractionModel::SelectionState SelectionState;

  DLSObjectPayload(DLSObjectInteractionModel *model, LabelImageWrapper *seg, unsigned int time_point,
                   LabelImageWrapper::ObjectIdDelta *delta,
                   const SelectionState &before, const SelectionState &after)
    : m_Model(model), m_Generation(model->GetObjectGeneration()), m_Seg(seg), m_TimePoint(time_point),
      m_Delta(delta), m_Before(before), m_After(after) {}

  void OnUndo() override
  {
    if(m_Model->GetObjectGeneration() != m_Generation)
      return;
    m_Seg->ApplyObjectIdDelta(m_TimePoint, m_Delta.get(), false);
    m_Model->RestoreSelection(m_Before);
  }

  void OnRedo() override
  {
    if(m_Model->GetObjectGeneration() != m_Generation)
      return;
    m_Seg->ApplyObjectIdDelta(m_TimePoint, m_Delta.get(), true);
    m_Model->RestoreSelection(m_After);
  }

private:
  DLSObjectInteractionModel *m_Model;
  unsigned long m_Generation;
  LabelImageWrapper *m_Seg;
  unsigned int m_TimePoint;
  std::unique_ptr<LabelImageWrapper::ObjectIdDelta> m_Delta;
  SelectionState m_Before, m_After;
};

// ---------------------------------------------------------------- the model

DLSObjectInteractionModel::DLSObjectInteractionModel()
{
}

void DLSObjectInteractionModel::SetParentModel(GlobalUIModel *parent)
{
  Superclass::SetParentModel(parent);

  // The objects belong to the selected segmentation layer and time point, and
  // the selected object always has the active label. When the layers, the
  // segmentation (including which layer is selected), the time point or the
  // active label change, the views are told that the selection may have
  // changed, and the event goes in the event bucket. The next time the model
  // is updated, OnUpdate() checks what still holds
  IRISApplication *driver = parent->GetDriver();
  Rebroadcast(driver, LayerChangeEvent(), SelectionChangeEvent());
  Rebroadcast(driver, SegmentationChangeEvent(), SelectionChangeEvent());
  Rebroadcast(driver, CursorTimePointUpdateEvent(), SelectionChangeEvent());
  Rebroadcast(driver->GetGlobalState()->GetDrawingColorLabelModel(), ValueChangedEvent(),
              SelectionChangeEvent());
}

void DLSObjectInteractionModel::OnUpdate()
{
  // The events that brought us here were already passed on to the views as
  // SelectionChangeEvent, so nothing here fires events. This matters, since
  // the model is updated when the views draw the selection
  this->CheckObjectsAreCurrent();

  // The selected object always has the active label, so if the user picked
  // another label, the object is deselected. Undo and redo change the label
  // to that of the object they select, so the two still match then
  LabelType active = m_Parent->GetDriver()->GetGlobalState()->GetDrawingColorLabel();
  if(m_Selected && m_Selected->label != active)
    {
    m_Selected = nullptr;
    m_SelectedMaskCacheValid = false;
    }
}

void DLSObjectInteractionModel::ForgetObjects()
{
  // The object ids go with the objects, so that no ids are left in the
  // segmentation that don't belong to any object. There is only one set of
  // objects, so we just drop the ids of all the segmentation layers. The undo
  // points of the forgotten objects can tell that their objects are gone from
  // the generation (see DLSObjectPayload)
  IRISApplication *driver = m_Parent->GetDriver();
  if(driver->IsMainImageLoaded())
    for(LayerIterator it = driver->GetCurrentImageData()->GetLayers(LABEL_ROLE); !it.IsAtEnd(); ++it)
      if(auto *seg = dynamic_cast<LabelImageWrapper *>(it.GetLayer()))
        seg->DropObjectIds();
  m_ObjectGeneration++;

  m_Objects.clear();
  m_Selected = nullptr;
  m_ServerAt.valid = false;
  m_HoverCacheValid = m_SelectedMaskCacheValid = false;
}

void DLSObjectInteractionModel::CheckObjectsAreCurrent()
{
  // The objects belong to one segmentation layer at one time point (all of
  // them to the same one, since the others are forgotten). If the user
  // switched to another layer or time point, or the layer's object ids are
  // gone because its image was replaced, the objects no longer mean anything
  // and are forgotten, and their ids are dropped from the segmentation
  if(m_Objects.empty())
    return;

  LabelImageWrapper *seg = m_Parent->GetDriver()->GetSelectedSegmentationLayer();
  const DLSObject *any = m_Objects.begin()->second.get();
  bool stale = !seg || seg->GetUniqueId() != any->layer_id || seg->GetTimePointIndex() != any->time_point;

  // If no object has any steps in effect, there may be no object id image
  // yet, and that's fine
  if(!stale && !seg->GetObjectIdImage())
    for(const auto &p : m_Objects)
      if(p.second->k > 0)
        stale = true;

  if(stale)
    this->ForgetObjects();
}

void DLSObjectInteractionModel::CheckCaches()
{
  // The caches are cleared if the labels or the object ids have been modified
  // since they were filled
  LabelImageWrapper *seg = m_Parent->GetDriver()->GetSelectedSegmentationLayer();
  itk::ModifiedTimeType t = 0;
  if(seg)
    {
    t = seg->GetImage()->GetMTime();
    if(seg->GetObjectIdImage())
      t = std::max(t, seg->GetObjectIdImage()->GetMTime());
    }
  if(t != m_CacheTime)
    {
    m_HoverCacheValid = m_SelectedMaskCacheValid = false;
    m_CacheTime = t;
    }
}

DLSObjectInteractionModel::SelectionState DLSObjectInteractionModel::CurrentSelection() const
{
  SelectionState state;
  if(m_Selected)
    {
    state.id = m_Selected->id;
    state.k = m_Selected->k;
    state.handle = m_Selected->undo_handle;
    }
  return state;
}

void DLSObjectInteractionModel::RestoreSelection(const SelectionState &state)
{
  auto it = m_Objects.find(state.id);
  DLSObject *obj = it == m_Objects.end() ? nullptr : it->second.get();
  if(obj)
    {
    obj->k = std::min(state.k, (unsigned int) obj->steps.size());

    // If we went back to before the object's first step, and it didn't start
    // from a selected region, there is nothing left of it to select
    if(obj->k == 0 && obj->start.IsEmpty())
      obj = nullptr;
    }

  m_Selected = obj;
  m_HoverCacheValid = m_SelectedMaskCacheValid = false;

  // The selected object always has the active label, so if undo goes back to
  // an object of another label, that label becomes active
  GlobalState *gs = m_Parent->GetDriver()->GetGlobalState();
  if(obj && obj->label != gs->GetDrawingColorLabel())
    gs->SetDrawingColorLabel(obj->label);

  this->InvokeEvent(SelectionChangeEvent());
}

void DLSObjectInteractionModel::Deselect()
{
  if(m_Selected)
    {
    m_Selected = nullptr;
    m_SelectedMaskCacheValid = false;
    this->InvokeEvent(SelectionChangeEvent());
    }
}

bool DLSObjectInteractionModel::Pick(const Vector3i &voxel)
{
  // While the server works on an interaction, the progress display processes
  // events, and a pick could change the selection under that interaction
  if(m_InteractionInProgress)
    return false;

  const Region *r = this->GetSelectableAt(voxel, true);
  if(!r)
    {
    m_LastReason = "pick on background";
    return false;
    }

  // The region is copied, since it lives in the hover cache, which may be
  // filled again by anyone listening to the events fired below. The selected
  // object always has the active label, so the label is changed first, which
  // deselects the old object
  Region region = *r;
  GlobalState *gs = m_Parent->GetDriver()->GetGlobalState();
  if(region.label != gs->GetDrawingColorLabel())
    gs->SetDrawingColorLabel(region.label);
  this->Select(region);
  m_LastReason = "picked an object of label " + std::to_string(region.label);
  return true;
}

DLSMask DLSObjectInteractionModel::VoxelsInImage(const DLSObject *obj)
{
  LabelImageWrapper *seg = m_Parent->GetDriver()->GetSelectedSegmentationLayer();
  auto *labels = seg->GetImage();
  auto *ids = seg->GetObjectIdImage();
  RegionType full = labels->GetBufferedRegion();
  DLSMask mask(full);

  // The object's voxels are the ones with its id and its label, and they can
  // only be found within its extent
  RegionType region = obj->extent;
  if(!ids || !region.Crop(full))
    return mask;

  // A large object has millions of voxels but only thousands of runs, so we
  // read each row of the extent from the runs of the labels and the object ids,
  // going through the two rows together without making lists of their pieces
  itk::IndexValueType x_lo = region.GetIndex(0), x_hi = region.GetUpperIndex()[0] + 1;
  auto has_label = [obj](LabelType l) { return l == obj->label; };
  auto has_id = [obj](ObjectIdType o) { return o == obj->id; };
  for(itk::IndexValueType z = region.GetIndex(2); z <= region.GetUpperIndex()[2]; z++)
    for(itk::IndexValueType y = region.GetIndex(1); y <= region.GetUpperIndex()[1]; y++)
      RLERowPieces::ForEachIntersection(RLERowPieces::Iterate(labels, y, z, has_label),
                                        RLERowPieces::Iterate(ids, y, z, has_id),
                                        [&](itk::IndexValueType x0, itk::IndexValueType x1) {
                                          x0 = std::max(x0, x_lo);
                                          x1 = std::min(x1, x_hi);
                                          if(x0 < x1)
                                            mask.AppendRun({{ x0, y, z }}, x1 - x0);
                                        });
  return mask;
}

DLSObject *DLSObjectInteractionModel::GetSelectedObject()
{
  this->Update();
  return m_Selected;
}

const DLSMask *DLSObjectInteractionModel::GetSelectedMask()
{
  this->Update();
  this->CheckCaches();
  if(!m_Selected)
    return nullptr;
  if(!m_SelectedMaskCacheValid)
    {
    // Before its first step, an object has no voxels yet, and what we show
    // is its starting voxels
    m_SelectedMaskCache = m_Selected->k > 0 ? this->VoxelsInImage(m_Selected) : m_Selected->start;
    m_SelectedMaskCacheValid = true;
    }
  return &m_SelectedMaskCache;
}

const DLSObjectInteractionModel::Region *
DLSObjectInteractionModel::GetSelectableAt(const Vector3i &voxel, bool any_label)
{
  this->Update();
  this->CheckCaches();
  LabelImageWrapper *seg = m_Parent->GetDriver()->GetSelectedSegmentationLayer();
  if(!seg)
    return nullptr;

  auto *labels = seg->GetImage();
  RegionType full = labels->GetBufferedRegion();
  itk::Index<3> idx = to_itkIndex(voxel);
  if(!full.IsInside(idx))
    return nullptr;

  // Nothing to select on the clear label, or on another label unless any
  // label will do
  LabelType label = labels->GetPixel(idx);
  LabelType active = m_Parent->GetDriver()->GetGlobalState()->GetDrawingColorLabel();
  if(label == 0 || (!any_label && label != active))
    return nullptr;

  // The selected object is already selected
  const DLSMask *sel = this->GetSelectedMask();
  if(sel && sel->Contains(idx))
    return nullptr;

  // As the mouse moves within one region, the region found last time is
  // still the right one
  if(m_HoverCacheValid && m_HoverCache.label == label && m_HoverCache.mask.Contains(idx))
    return &m_HoverCache;

  // An object made with the AI brush is selected as a whole, even if it is in
  // several pieces
  auto *ids = seg->GetObjectIdImage();
  ObjectIdType id = ids ? ids->GetPixel(idx) : 0;
  auto it_obj = m_Objects.find(id);
  if(id && it_obj != m_Objects.end() && it_obj->second->label == label)
    {
    m_HoverCache.mask = this->VoxelsInImage(it_obj->second.get());
    m_HoverCache.object_id = id;
    }
  else
    {
    // Any other voxel selects the connected region of its label, made up of
    // voxels that don't belong to any object, i.e., that don't have the id of
    // an object of this label
    auto owned = [&](ObjectIdType o) {
      auto it = m_Objects.find(o);
      return it != m_Objects.end() && it->second->label == label;
    };
    m_HoverCache.mask = ConnectedRegion(labels, ids, idx, label, owned);
    m_HoverCache.object_id = 0;
    }

  m_HoverCache.label = label;
  m_HoverCacheValid = true;
  return &m_HoverCache;
}

void DLSObjectInteractionModel::SetHover(unsigned int view, const Vector3i &voxel, bool pick_modifier)
{
  m_HoverOn = true;
  m_HoverView = view;
  m_HoverVoxel = voxel;
  m_HoverPick = pick_modifier;
  this->CheckHoverChange();
}

void DLSObjectInteractionModel::ClearHover(unsigned int view)
{
  // Only the view the mouse was in can let go of the hover
  if(m_HoverOn && m_HoverView == view)
    {
    m_HoverOn = false;
    this->CheckHoverChange();
    }
}

const DLSMask *DLSObjectInteractionModel::GetHoverMask(unsigned int view)
{
  if(!m_HoverOn || view != m_HoverView || m_InteractionInProgress)
    return nullptr;

  // The region is looked up each time, since the segmentation may have
  // changed under the mouse. This is cheap while the mouse stays within the
  // region (see GetSelectableAt)
  const Region *r = this->GetSelectableAt(m_HoverVoxel, m_HoverPick);
  return r ? &r->mask : nullptr;
}

void DLSObjectInteractionModel::CheckHoverChange()
{
  // The views only need to be drawn again when the mouse goes from one region
  // to another, or in or out of one, rather than every time it moves
  HoverSummary now;
  if(const DLSMask *mask = this->GetHoverMask(m_HoverView))
    {
    const Region *r = this->GetSelectableAt(m_HoverVoxel, m_HoverPick);
    now.view = m_HoverView;
    now.label = r->label;
    now.object_id = r->object_id;
    now.count = mask->GetCount();
    now.box = mask->GetBoundingBox();
    }
  if(now != m_LastHover)
    {
    m_LastHover = now;
    this->InvokeEvent(HoverChangeEvent());
    }
}

const DLSObject *DLSObjectInteractionModel::GetObject(ObjectIdType id) const
{
  auto it = m_Objects.find(id);
  return it == m_Objects.end() ? nullptr : it->second.get();
}

void DLSObjectInteractionModel::DropUnusedObjects()
{
  // The undo history holds copies of an object's handle, so an object whose
  // handle has no other copies can't be selected by undo or redo
  for(auto it = m_Objects.begin(); it != m_Objects.end(); )
    {
    const DLSObject *obj = it->second.get();
    if(obj != m_Selected && obj->k == 0 && obj->undo_handle.use_count() == 1)
      it = m_Objects.erase(it);
    else
      ++it;
    }
}

DLSObject *DLSObjectInteractionModel::NewObject(const DLSMask &start)
{
  // This is the only place objects are made, so dropping the unused ones here
  // keeps them from piling up
  this->DropUnusedObjects();

  LabelImageWrapper *seg = m_Parent->GetDriver()->GetSelectedSegmentationLayer();
  auto obj = std::make_unique<DLSObject>();
  obj->id = m_NextId++;
  obj->label = m_Parent->GetDriver()->GetGlobalState()->GetDrawingColorLabel();
  obj->layer_id = seg->GetUniqueId();
  obj->time_point = seg->GetTimePointIndex();
  obj->start = start;
  obj->extent = start.GetBoundingBox();
  DLSObject *p = obj.get();
  m_Objects[p->id] = std::move(obj);
  return p;
}

void DLSObjectInteractionModel::Select(const Region &region)
{
  // A region that is an object selects the object. Any other region becomes
  // the starting point of a new object. The old selection is let go of
  // first, so that if it was never worked on, NewObject drops it
  auto it = m_Objects.find(region.object_id);
  if(region.object_id && it != m_Objects.end() && it->second->label == region.label)
    m_Selected = it->second.get();
  else
    {
    m_Selected = nullptr;
    m_Selected = this->NewObject(region.mask);
    }

  m_SelectedMaskCacheValid = false;
  this->InvokeEvent(SelectionChangeEvent());
}

DLSObjectInteractionModel::Decision DLSObjectInteractionModel::Decide(const Interaction &it)
{
  GlobalState *gs = m_Parent->GetDriver()->GetGlobalState();
  LabelImageWrapper *seg = m_Parent->GetDriver()->GetSelectedSegmentationLayer();
  auto *labels = seg->GetImage();
  RegionType full = labels->GetBufferedRegion();
  LabelType active = gs->GetDrawingColorLabel();

  const DLSMask *sel = this->GetSelectedMask();
  auto in_sel = [sel](const itk::Index<3> &v) { return sel && sel->Contains(v); };
  itk::Index<3> seed = to_itkIndex(it.prompt.point);

  // The rules here are the ones in the class description. Each one records
  // its reason in m_LastReason, which helps a lot when debugging.
  //
  // Exclude interactions always act on the selected object, and do nothing
  // if nothing is selected
  if(!it.prompt.foreground)
    {
    if(m_Selected)
      return m_LastReason = "exclude: acts on the selection", ADD;
    return m_LastReason = "exclude with nothing selected", DONE;
    }

  if(it.prompt.type == AbstractDLSBackend::Prompt::POINT)
    {
    // A click in the selected object adds to it, and so does any click with
    // the add modifier (Shift)
    if(in_sel(seed))
      return m_LastReason = "click in the selection", ADD;
    if(it.add && m_Selected)
      return m_LastReason = "add modifier", ADD;

    // A plain click on another object of the active label selects it, without
    // running the model. A click inside an object of another label doesn't
    // select it, though. It is a prompt like any other, so that the user can
    // segment a structure inside another one (e.g., a tumour in the liver)
    if(const Region *r = this->GetSelectableAt(it.prompt.point, false))
      {
      Region region = *r;
      this->Select(region);
      return m_LastReason = "click on an object: selected", DONE;
      }
    }
  else
    {
    // A scribble or lasso that starts on another object of the active label
    // selects that object, and the prompt goes to it
    if(full.IsInside(seed) && labels->GetPixel(seed) == active && !in_sel(seed))
      {
      if(const Region *r = this->GetSelectableAt(it.prompt.point, false))
        {
        Region region = *r;
        this->Select(region);
        return m_LastReason = "stroke starts on another object: selected it", ADD;
        }
      }

    // Otherwise we check whether the stroke touches the selected object, or
    // any other voxel of the active label along the way
    bool touches_sel = false;
    itk::Index<3> other;
    bool touches_other = false;
    it.prompt.mask.ForEachRun([&](const itk::Index<3> &start, size_t length) {
      itk::Index<3> v = start;
      for(size_t i = 0; i < length; i++, v[0]++)
        {
        if(in_sel(v))
          touches_sel = true;
        else if(!touches_other && labels->GetPixel(v) == active)
          {
          touches_other = true;
          other = v;
          }
        }
    });

    // A stroke that touches the selected object adds to it. One that runs
    // into another object of the active label also adds to the selected
    // object (the result won't cover the other object's voxels anyway), or if
    // nothing is selected, selects the object it ran into and adds to that
    if(touches_sel)
      return m_LastReason = "stroke touches the selection", ADD;
    if(touches_other)
      {
      if(!m_Selected)
        {
        if(const Region *r = this->GetSelectableAt(Vector3i(other[0], other[1], other[2]), false))
          {
          Region region = *r;
          this->Select(region);
          }
        return m_LastReason = "stroke over another object, nothing selected: selected it", ADD;
        }
      return m_LastReason = "stroke over another object: acts on the selection", ADD;
      }
    }

  // The interaction doesn't touch any object of the active label. With nothing
  // selected, it starts a new object. With the add modifier (Shift), it adds
  // to the selected object. Clicks were handled above, so this is for
  // scribbles and lassos. Otherwise we can't tell whether the user means to
  // extend the selected object or start another one, so we ask
  if(!m_Selected)
    return m_LastReason = "touches no object of the active label, nothing selected", NEW;
  if(it.add)
    return m_LastReason = "touches no object of the active label: add modifier", ADD;

  DLSObjectChoiceDelegate::Choice choice =
    m_ChoiceDelegate ? m_ChoiceDelegate->AskAddOrNew(this, it) : DLSObjectChoiceDelegate::ADD;
  if(choice == DLSObjectChoiceDelegate::ADD)
    return m_LastReason = "touches no object of the active label: asked, add", ADD;
  if(choice == DLSObjectChoiceDelegate::NEW)
    return m_LastReason = "touches no object of the active label: asked, new", NEW;
  m_Cancelled = true;
  return m_LastReason = "touches no object of the active label: asked, cancelled", DONE;
}

void DLSObjectInteractionModel::SyncServer(DLSObject *obj)
{
  // Nothing to do if the server is still where we left it. The state
  // generation changes if the server may have lost its state in the meantime
  unsigned long generation = m_Backend->GetStateGeneration();
  if(m_ServerAt.valid && m_ServerAt.id == obj->id && m_ServerAt.k == obj->k &&
     m_ServerAt.generation == generation)
    return;

  // The server is given the mask it had after step k, along with the prompts
  // that led to it, so that it can carry on from there exactly as if it had
  // never left. Manual edits are not prompts, so they are left out, but the
  // mask includes them
  const DLSMask &mask = obj->k > 0 ? obj->steps[obj->k - 1].server : obj->start;
  std::vector<AbstractDLSBackend::Prompt> prompts;
  for(unsigned int i = 0; i < obj->k; i++)
    if(obj->steps[i].has_prompt)
      prompts.push_back(obj->steps[i].prompt);

  // A brand new object only needs a reset. If restoring fails, we don't know
  // what the server has, so the state is marked invalid until it succeeds
  m_ServerAt.valid = false;
  if(mask.IsEmpty() && prompts.empty())
    m_Backend->Reset();
  else
    m_Backend->RestoreState(mask, prompts);

  m_ServerAt.valid = true;
  m_ServerAt.id = obj->id;
  m_ServerAt.k = obj->k;
  m_ServerAt.generation = m_Backend->GetStateGeneration();
}

DLSObjectInteractionModel::Outcome DLSObjectInteractionModel::DoInteract(const Interaction &it)
{
  LabelImageWrapper *seg = m_Parent->GetDriver()->GetSelectedSegmentationLayer();
  if(!seg)
    throw IRISException("There is no segmentation for the AI brush to work on");

  // Catch up with any changes upstream (see OnUpdate)
  this->Update();
  m_LastReason.clear();
  m_Cancelled = false;

  // Work out which object the interaction is about. If it was only a
  // selection, or the user cancelled, we are done
  DLSObject *selected_before = m_Selected;
  Decision d = this->Decide(it);
  if(d == DONE)
    {
    this->InvokeEvent(SelectionChangeEvent());
    if(m_Cancelled)
      return CANCELLED;
    return m_Selected != selected_before ? SELECTED : NOTHING;
    }

  DLSObject *obj;
  SelectionState before;
  if(d == NEW || !m_Selected)
    {
    // We remember the selection from before the new object, so that undoing
    // the new object's first step selects whatever was selected then
    before = this->CurrentSelection();
    obj = m_Selected = this->NewObject(DLSMask());
    }
  else
    {
    // The object may have changed since its last step, e.g., the user erased
    // some of it with the regular paintbrush, or another object covered some
    // of its voxels. If so, the change is recorded as a step of its own, so
    // that the server is told about it before the prompt
    obj = m_Selected;
    if(obj->k > 0)
      {
      DLSMask now = this->VoxelsInImage(obj);
      if(now != obj->VoxelsInHistory())
        {
        DLSObject::Step manual;
        manual.server = now;
        manual.voxels = now;
        obj->AddStep(manual);
        }
      }
    before = this->CurrentSelection();
    }
  m_SelectedMaskCacheValid = false;

  size_t changed = this->RunPrompt(obj, it, before);
  m_LastReason += ", " + std::to_string(changed) + " voxels changed";
  this->InvokeEvent(SelectionChangeEvent());
  return APPLIED;
}

size_t DLSObjectInteractionModel::RunPrompt(DLSObject *obj, const Interaction &it, const SelectionState &before)
{
  // The server only keeps a few sessions, and may have ended ours if it hasn't
  // been used for a while. If that happens, the backend starts a new session,
  // and we restore the object's state in it and try once more. While the
  // prompt runs, we can't be sure what state the server is in, so the server
  // state is marked invalid until the result is in
  DLSMask result;
  for(int attempt = 0; ; attempt++)
    {
    try
      {
      m_Backend->Prepare(it.model_id, it.layer);
      this->SyncServer(obj);
      m_ServerAt.valid = false;
      result = m_Backend->Interact(it.prompt);
      break;
      }
    catch(AbstractDLSBackend::SessionLostException &)
      {
      m_ServerAt.valid = false;
      if(attempt > 0)
        throw;
      }
    }

  // The prompt goes into the object's history, so that it can be sent again
  // when the server's state is restored. A click doesn't need its mask
  DLSObject::Step step;
  step.has_prompt = true;
  step.prompt = it.prompt;
  if(step.prompt.type == AbstractDLSBackend::Prompt::POINT)
    step.prompt.mask = DLSMask();

  auto type = it.prompt.type;
  const char *name = type == AbstractDLSBackend::Prompt::POINT    ? "Deep learning point interaction"
                     : type == AbstractDLSBackend::Prompt::SCRIBBLE ? "Deep learning scribble interaction"
                                                                    : "Deep learning lasso interaction";
  size_t changed = this->ApplyResult(obj, result, step, name, before);

  // The server is now at the object's new step
  m_ServerAt.valid = true;
  m_ServerAt.id = obj->id;
  m_ServerAt.k = obj->k;
  m_ServerAt.generation = m_Backend->GetStateGeneration();
  return changed;
}

size_t DLSObjectInteractionModel::ApplyResult(DLSObject *obj, const DLSMask &result, const DLSObject::Step &step_in,
                                              const char *undo_name, const SelectionState &before)
{
  IRISApplication *driver = m_Parent->GetDriver();
  LabelImageWrapper *seg = driver->GetSelectedSegmentationLayer();
  auto *labels = seg->GetModifiableImage();
  RegionType full = labels->GetBufferedRegion();
  if(result.GetImageRegion() != full)
    throw IRISException("The deep learning server returned a segmentation that does not match the image");
  auto *ids = seg->GetOrCreateObjectIdImage();

  DLSObject::Step step = step_in;
  step.server = result;

  // Voxels can only change where the result has voxels, or where the object
  // has or may have had voxels, so we only need to look at that region
  RegionType region = DLSMask::Union(step.server.GetBoundingBox(), obj->extent);
  region = DLSMask::Union(region, obj->start.GetBoundingBox());
  if(!region.Crop(full))
    region = RegionType(full.GetIndex(), {{ 0, 0, 0 }});

  // The changes to the labels and the object ids are encoded for undo as we
  // go, and we also collect the object's voxels after this step
  auto *label_delta = new LabelImageWrapper::UndoManagerDelta();
  auto *id_delta = new LabelImageWrapper::ObjectIdDelta();
  label_delta->SetRegion(region);
  id_delta->SetRegion(region);
  DLSMask voxels(full);

  // The paint over rule, the same as when painting with the other tools
  PaintOverRule draw_over(driver->GetGlobalState()->GetDrawOverFilter(),
                          seg->GetDisplayMapping()->GetLabelColorTable());
  size_t changed = 0;

  // We go through each row of the region a stretch at a time, where a stretch
  // is as long as the labels, the object ids, the result and the starting
  // voxels all stay the same. Everything we decide below holds for a whole
  // stretch, except for what uncovered voxels go back to. A large object has
  // millions of voxels but only thousands of stretches. The new labels and
  // object ids of a row are written back as whole rows, rather than a voxel
  // at a time
  typedef LabelImageWrapper::ImageType::RLLine LabelLine;
  typedef LabelImageWrapper::ObjectIdImageType::RLLine IdLine;
  typedef DLSMask::RLEMaskImage::RLLine MaskLine;
  itk::IndexValueType x_full0 = full.GetIndex(0), x_full1 = full.GetUpperIndex()[0] + 1;
  itk::IndexValueType rx0 = region.GetIndex(0), rx1 = region.GetUpperIndex()[0] + 1;
  const auto &rbb = result.GetBoundingBox(), &sbb = obj->start.GetBoundingBox();
  for(itk::IndexValueType z = region.GetIndex(2); region.GetNumberOfPixels() > 0 && z <= region.GetUpperIndex()[2]; z++)
    for(itk::IndexValueType y = region.GetIndex(1); y <= region.GetUpperIndex()[1]; y++)
      {
      const LabelLine &old_labels = labels->GetBuffer()->GetPixel({{ y, z }});
      const IdLine &old_ids = ids->GetBuffer()->GetPixel({{ y, z }});
      RLERowPieces::RunCursor<LabelLine> cl(&old_labels, x_full0, x_full1);
      RLERowPieces::RunCursor<IdLine> co(&old_ids, x_full0, x_full1);
      RLERowPieces::RunCursor<MaskLine> cr(result.GetRow(y, z), rbb.GetIndex(0), rbb.GetUpperIndex()[0] + 1);
      RLERowPieces::RunCursor<MaskLine> cs(obj->k > 0 ? nullptr : obj->start.GetRow(y, z), sbb.GetIndex(0),
                                           sbb.GetUpperIndex()[0] + 1);

      // The new rows: what is left of the region stays as it is
      RLERowPieces::LineBuilder<LabelLine> new_labels;
      RLERowPieces::LineBuilder<IdLine> new_ids;
      new_labels.AppendFrom(old_labels, x_full0, x_full0, rx0);
      new_ids.AppendFrom(old_ids, x_full0, x_full0, rx0);
      bool row_changed = false;

      // A stretch of new labels and object ids, from x, n voxels long
      auto put = [&](itk::IndexValueType x, itk::IndexValueType n, LabelType l, ObjectIdType o,
                     LabelType nl, ObjectIdType no) {
        label_delta->Encode(nl - l, n);
        id_delta->Encode(no - o, n);
        new_labels.Append(nl, n);
        new_ids.Append(no, n);
        if(nl != l)
          changed += n;
        if(nl != l || no != o)
          row_changed = true;
        if(no == obj->id && nl == obj->label)
          voxels.AppendRun({{ x, y, z }}, n);
      };

      for(itk::IndexValueType x = rx0; x < rx1; )
        {
        cl.Seek(x);
        co.Seek(x);
        cr.Seek(x);
        cs.Seek(x);
        itk::IndexValueType end = std::min({ cl.RunEnd(), co.RunEnd(), cr.RunEnd(), cs.RunEnd(), rx1 });
        LabelType l = cl.Value();
        ObjectIdType o = co.Value();
        bool in_result = cr.Value() != 0;

        // Are these the object's voxels? Before the first step, the starting
        // voxels are treated as if they were (see DLSObject). A starting
        // voxel may have the id of an object of another label that it was
        // painted over, which doesn't matter
        bool mine = l == obj->label && (o == obj->id || cs.Value() != 0);

        if(in_result && !mine && l != obj->label && draw_over.CanPaintOver(l))
          {
          // The result includes these voxels, so the step covers them, unless
          // they already have the object's label or the paint over rule
          // protects them. Voxels with the object's label that aren't the
          // object's voxels belong to another object, and we never want
          // objects to merge. The step remembers what was under the voxels,
          // unless they were clear
          if(l || o)
            step.covered.push_back({ {{ x, y, z }}, (size_t) (end - x), l, o });
          put(x, end - x, l, o, obj->label, obj->id);
          }
        else if(!in_result && mine)
          {
          // The result leaves out these voxels of the object, so they are
          // uncovered, and go back to what was under them. That can be
          // different along the stretch
          for(const auto &u : obj->UncoverRow(y, z, x, end))
            put(u.x0, u.x1 - u.x0, l, o, u.label, u.id);
          }
        else
          {
          // Nothing changes, except that starting voxels in the result are
          // given the object's id
          put(x, end - x, l, o, l, mine ? obj->id : o);
          }
        x = end;
        }

      // What is right of the region stays as it is. Rows that didn't change
      // are left alone
      new_labels.AppendFrom(old_labels, x_full0, rx1, x_full1);
      new_ids.AppendFrom(old_ids, x_full0, rx1, x_full1);
      if(row_changed)
        {
        labels->GetBuffer()->SetPixel({{ y, z }}, new_labels.GetLine());
        ids->GetBuffer()->SetPixel({{ y, z }}, new_ids.GetLine());
        }
      }
  label_delta->FinishEncoding();
  id_delta->FinishEncoding();

  step.voxels = voxels;
  obj->AddStep(step);

  // The undo point holds the label changes, and its payload holds the object
  // id changes and the selection before and after the step
  SelectionState after;
  after.id = obj->id;
  after.k = obj->k;
  after.handle = obj->undo_handle;
  auto payload = std::make_shared<DLSObjectPayload>(this, seg, seg->GetTimePointIndex(), id_delta, before, after);

  // A step that changed no labels still needs its undo point, since the
  // prompt is in the object's history (undoing it takes the server back a
  // step), but undoing it changes nothing the user can see. The name says so
  std::string name = changed ? undo_name : std::string(undo_name) + " (no change)";
  seg->StoreUndoPoint(name.c_str(), label_delta, payload);

  // Let everyone know the segmentation changed
  seg->PixelsModified();
  ids->Modified();
  m_HoverCacheValid = m_SelectedMaskCacheValid = false;
  driver->RecordCurrentLabelUse();
  driver->InvokeEvent(SegmentationChangeEvent());
  return changed;
}

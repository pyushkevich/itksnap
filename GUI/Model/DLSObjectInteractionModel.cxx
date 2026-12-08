#include "DLSObjectInteractionModel.h"
#include "GlobalUIModel.h"
#include "IRISApplication.h"
#include "GlobalState.h"
#include "UndoDataManager.h"
#include "SNAPEventListenerCallbacks.h"
#include <itkImageRegionConstIteratorWithIndex.h>
#include <algorithm>
#include <tuple>

// ---------------------------------------------------------------- regions

typedef itk::ImageRegion<3> RegionType;

static RegionType Union(const RegionType &a, const RegionType &b)
{
  return DLSMask::Union(a, b);
}

// Call f(index, offset) for each voxel of a region. The voxels are visited in
// the same order as ITK's region iterators (x fastest), so this can be used
// alongside iterators over the same region. The offset is the voxel's offset
// in the full image region, which is how DLSMask numbers voxels
template <class F>
static void ForEachVoxel(const RegionType &region, const RegionType &image_region, F f)
{
  itk::Index<3> idx = region.GetIndex();
  auto sz = region.GetSize();
  for(itk::SizeValueType z = 0; z < sz[2]; z++)
    for(itk::SizeValueType y = 0; y < sz[1]; y++)
      {
      idx[2] = region.GetIndex(2) + z;
      idx[1] = region.GetIndex(1) + y;
      idx[0] = region.GetIndex(0);
      size_t offset = DLSMask::Offset(image_region, idx);
      for(itk::SizeValueType x = 0; x < sz[0]; x++, idx[0]++, offset++)
        f(idx, offset);
      }
}

// A piece of an image row, from x0 up to (but not including) x1. The flood fill
// below uses the seen flag to mark the pieces it has already reached
namespace
{
struct RowSegment
{
  itk::IndexValueType x0, x1;
  bool seen;
};
typedef std::vector<RowSegment> RowSegments;
}

// Find the pieces of a run-length encoded row whose values pass a test. The
// row starts at x. Runs that pass the test and touch each other are joined into
// one piece, since a row can have two runs with the same value next to each
// other
template <class TImage, class F>
static RowSegments RowPieces(const TImage *image, itk::IndexValueType y, itk::IndexValueType z,
                             itk::IndexValueType x, F test)
{
  RowSegments out;
  for(const auto &run : image->GetBuffer()->GetPixel({{ y, z }}))
    {
    if(test(run.second))
      {
      if(!out.empty() && out.back().x1 == x)
        out.back().x1 += run.first;
      else
        out.push_back({ x, x + (itk::IndexValueType) run.first, false });
      }
    x += run.first;
    }
  return out;
}

// The parts of a row that are covered by both lists of pieces. Both lists must
// be sorted along x
static RowSegments Intersect(const RowSegments &a, const RowSegments &b)
{
  RowSegments out;
  for(size_t i = 0, j = 0; i < a.size() && j < b.size(); )
    {
    itk::IndexValueType x0 = std::max(a[i].x0, b[j].x0), x1 = std::min(a[i].x1, b[j].x1);
    if(x0 < x1)
      out.push_back({ x0, x1, false });
    if(a[i].x1 < b[j].x1)
      i++;
    else
      j++;
    }
  return out;
}

// Find the connected region (6-neighborhood) of a label around a seed voxel,
// using only voxels that don't belong to any object. This is what a click on a
// segmentation that wasn't made with the AI brush selects.
//
// A large region, like a liver, can have millions of voxels but only thousands
// of runs, so rather than going voxel by voxel, we fill a piece of a row at a
// time, reading the runs of the labels and object ids directly. The seed is
// always included in the region, as it would be in a regular flood fill, even
// if it has an object id (left over from an object that was forgotten)
static DLSMask ConnectedRegion(const LabelImageWrapper::ImageType *labels,
                               const LabelImageWrapper::ObjectIdImageType *ids,
                               const itk::Index<3> &seed, LabelType label)
{
  RegionType full = labels->GetBufferedRegion();
  itk::IndexValueType x_start = full.GetIndex(0), y0 = full.GetIndex(1), z0 = full.GetIndex(2);
  itk::IndexValueType ny = full.GetSize(1), nz = full.GetSize(2);

  // The pieces of each row that could be part of the region. A row is only
  // read when the fill first gets to it
  std::vector<RowSegments> rows(ny * nz);
  std::vector<bool> row_done(ny * nz, false);
  std::vector<size_t> rows_used;
  auto get_row = [&](size_t r) -> RowSegments & {
    if(!row_done[r])
      {
      itk::IndexValueType y = y0 + r % ny, z = z0 + r / ny;
      rows[r] = RowPieces(labels, y, z, x_start, [label](LabelType l) { return l == label; });
      if(ids)
        rows[r] = Intersect(rows[r], RowPieces(ids, y, z, x_start, [](LabelImageWrapper::ObjectIdType id) {
                                                 return id == 0;
                                               }));
      row_done[r] = true;
      rows_used.push_back(r);
      }
    return rows[r];
  };

  // We start with the piece that contains the seed. If the seed has an object
  // id, it won't be in any piece, so we make a piece just for it, joined with
  // any pieces next to it
  size_t r_seed = (seed[1] - y0) + ny * (seed[2] - z0);
  RowSegments &seed_row = get_row(r_seed);
  auto it = std::find_if(seed_row.begin(), seed_row.end(),
                         [&](const RowSegment &s) { return s.x1 > seed[0]; });
  if(it == seed_row.end() || it->x0 > seed[0])
    {
    RowSegment s = { seed[0], seed[0] + 1, false };
    if(it != seed_row.end() && it->x0 == s.x1)
      {
      s.x1 = it->x1;
      it = seed_row.erase(it);
      }
    if(it != seed_row.begin() && std::prev(it)->x1 == s.x0)
      {
      s.x0 = std::prev(it)->x0;
      it = seed_row.erase(std::prev(it));
      }
    it = seed_row.insert(it, s);
    }
  it->seen = true;

  // From each piece reached, the fill spreads to the pieces in the rows above,
  // below, in front and behind that overlap it along x
  std::vector<std::pair<size_t, size_t>> stack = { { r_seed, (size_t) (it - seed_row.begin()) } };
  while(!stack.empty())
    {
    auto [r, i] = stack.back();
    stack.pop_back();
    itk::IndexValueType a = rows[r][i].x0, b = rows[r][i].x1;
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
  extent = Union(extent, step.owned.GetBoundingBox());
}

std::pair<LabelType, DLSObject::ObjectIdType> DLSObject::Under(const itk::Index<3> &index, size_t offset) const
{
  // We go back through the steps to find the one that took the voxel, i.e.,
  // the last step that owned the voxel when the step before it didn't. Only
  // the first k steps are searched, since the others were undone. This is why
  // we can't just keep one value per voxel for the whole object: after an
  // undo, that value might come from a step that is no longer in effect
  for(unsigned int i = k; i > 0; i--)
    {
    const DLSMask &before = i > 1 ? steps[i - 2].owned : start;
    if(!before.Contains(index))
      {
      const auto &taken = steps[i - 1].taken;
      auto it = std::lower_bound(taken.begin(), taken.end(), offset,
                                 [](const Taken &t, size_t o) { return t.offset < o; });
      if(it != taken.end() && it->offset == offset)
        return std::make_pair(it->label, it->id);

      // Not listed, so the step took it from the clear label
      break;
      }
    }

  // Either the step took it from the clear label, or it's a starting voxel
  return std::make_pair((LabelType) 0, (ObjectIdType) 0);
}

// ---------------------------------------------------------------- undo

/**
  Each step of an object is stored as an undo point. The label changes go in
  the undo point's deltas as usual, and this payload carries everything else
  that has to be put back on undo and redo: the changes to the object ids, and
  which object was selected (and at which step) before and after the step.
  */
class DLSObjectPayload : public UndoCommitPayload
{
public:
  typedef DLSObjectInteractionModel::SelectionState SelectionState;

  DLSObjectPayload(DLSObjectInteractionModel *model, LabelImageWrapper *seg, unsigned int time_point,
                   LabelImageWrapper::ObjectIdDelta *delta,
                   const SelectionState &before, const SelectionState &after)
    : m_Model(model), m_Seg(seg), m_TimePoint(time_point), m_Delta(delta), m_Before(before), m_After(after) {}

  void OnUndo() override
  {
    m_Seg->ApplyObjectIdDelta(m_TimePoint, m_Delta.get(), false);
    m_Model->RestoreSelection(m_Before);
  }

  void OnRedo() override
  {
    m_Seg->ApplyObjectIdDelta(m_TimePoint, m_Delta.get(), true);
    m_Model->RestoreSelection(m_After);
  }

private:
  DLSObjectInteractionModel *m_Model;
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
  // and are forgotten. We don't reset m_NextId though, so that a new object
  // never gets the id of voxels left over from an old one
  if(m_Objects.empty())
    return;

  LabelImageWrapper *seg = m_Parent->GetDriver()->GetSelectedSegmentationLayer();
  const DLSObject *any = m_Objects.begin()->second.get();
  bool stale = !seg || seg->GetUniqueId() != any->layer_id || seg->GetTimePointIndex() != any->time_point;

  // If no object has taken any voxels yet, there may be no object ids yet
  // either, and that's fine
  if(!stale && !seg->GetObjectIdImage())
    for(const auto &p : m_Objects)
      if(p.second->IsClaimed() && p.second->k > 0)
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

DLSMask DLSObjectInteractionModel::OwnedVoxels(const DLSObject *obj)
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

  itk::ImageRegionConstIterator<LabelImageWrapper::ImageType> itL(labels, region);
  itk::ImageRegionConstIterator<LabelImageWrapper::ObjectIdImageType> itO(ids, region);
  ForEachVoxel(region, full, [&](const itk::Index<3> &idx, size_t offset) {
    if(itO.Get() == obj->id && itL.Get() == obj->label)
      mask.Append(offset, idx);
    ++itL;
    ++itO;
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
    // Before its first step, an object doesn't own any voxels yet, and what
    // we show is the region it was selected from
    m_SelectedMaskCache = m_Selected->IsClaimed() ? this->OwnedVoxels(m_Selected) : m_Selected->start;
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
  size_t offset = DLSMask::Offset(full, idx);
  if(label == 0 || (!any_label && label != active))
    return nullptr;

  // The selected object is already selected
  const DLSMask *sel = this->GetSelectedMask();
  if(sel && sel->Contains(offset))
    return nullptr;

  // As the mouse moves within one region, the region found last time is
  // still the right one
  if(m_HoverCacheValid && m_HoverCache.label == label && m_HoverCache.mask.Contains(offset))
    return &m_HoverCache;

  // An object made with the AI brush is selected as a whole, even if it is in
  // several pieces
  auto *ids = seg->GetObjectIdImage();
  ObjectIdType id = ids ? ids->GetPixel(idx) : 0;
  auto it_obj = m_Objects.find(id);
  if(id && it_obj != m_Objects.end() && it_obj->second->label == label)
    {
    m_HoverCache.mask = this->OwnedVoxels(it_obj->second.get());
    m_HoverCache.object_id = id;
    }
  else
    {
    // Any other voxel selects the connected region of its label, made up of
    // voxels that don't belong to any object
    m_HoverCache.mask = ConnectedRegion(labels, ids, idx, label);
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
  auto in_sel = [sel](size_t offset) { return sel && sel->Contains(offset); };
  itk::Index<3> seed_idx = to_itkIndex(it.prompt.point);
  size_t seed = DLSMask::Offset(full, seed_idx);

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
    if(full.IsInside(seed_idx) && labels->GetPixel(seed_idx) == active && !in_sel(seed))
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
        if(in_sel(DLSMask::Offset(full, v)))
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
    // object (the result won't take the other object's voxels anyway), or if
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
    // some of it with the regular paintbrush, or another object took some of
    // its voxels. If so, the change is recorded as a step of its own, so that
    // the server is told about it before the prompt
    obj = m_Selected;
    if(obj->IsClaimed() && obj->k > 0)
      {
      DLSMask now = this->OwnedVoxels(obj);
      if(now != obj->Expected())
        {
        DLSObject::Step manual;
        manual.server = now;
        manual.owned = now;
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
  bool claimed = obj->IsClaimed();

  // Voxels can only change where the result has voxels, or where the object
  // has or may have had voxels, so we only need to look at that region
  RegionType region = Union(step.server.GetBoundingBox(), obj->extent);
  region = Union(region, obj->start.GetBoundingBox());
  if(!region.Crop(full))
    region = RegionType(full.GetIndex(), {{ 0, 0, 0 }});

  // The changes to the labels and the object ids are encoded for undo as we
  // go, and we also collect the voxels the object owns after this step
  auto *label_delta = new LabelImageWrapper::UndoManagerDelta();
  auto *id_delta = new LabelImageWrapper::ObjectIdDelta();
  label_delta->SetRegion(region);
  id_delta->SetRegion(region);
  DLSMask owned(full);

  // The paint over rule, the same as when painting with the other tools
  DrawOverFilter draw_over = driver->GetGlobalState()->GetDrawOverFilter();
  size_t changed = 0;

  // The result is unpacked one row of the region at a time
  std::vector<unsigned char> res(region.GetSize(0));

  if(region.GetNumberOfPixels() > 0)
    {
    itk::ImageRegionIterator<LabelImageWrapper::ImageType> itL(labels, region);
    itk::ImageRegionIterator<LabelImageWrapper::ObjectIdImageType> itO(ids, region);
    ForEachVoxel(region, full, [&](const itk::Index<3> &idx, size_t offset) {
      if(idx[0] == region.GetIndex(0))
        result.FillRow(idx[1], idx[2], idx[0], res.size(), res.data());
      LabelType l = itL.Get();
      ObjectIdType o = itO.Get();
      LabelType nl = l;
      ObjectIdType no = o;

      // Is this one of the object's voxels? Before the first step, the
      // region the object was selected from counts too, and those voxels are
      // given the object's id now
      bool mine = (o == obj->id && l == obj->label) ||
                  (!claimed && o == 0 && l == obj->label && obj->start.Contains(offset));
      if(mine)
        no = obj->id;

      if(res[idx[0] - region.GetIndex(0)])
        {
        // The result includes this voxel, so the object takes it, unless the
        // voxel already has the object's label or the paint over rule protects
        // it. A voxel with the object's label that isn't the object's own
        // belongs to another object, and we never want objects to merge
        if(!mine && l != obj->label && draw_over.CanPaintOver(l))
          {
          // The step remembers what the voxel had, so that it can be given
          // back later if the object lets go of it
          if(l || o)
            step.taken.push_back({ offset, l, o });
          nl = obj->label;
          no = obj->id;
          }
        }
      else if(mine)
        {
        // The result no longer includes this voxel of the object, so it is
        // given back to whatever it had when the object took it
        std::tie(nl, no) = obj->Under(idx, offset);
        }

      label_delta->Encode(nl - l);
      id_delta->Encode(no - o);
      if(nl != l)
        {
        itL.Set(nl);
        changed++;
        }
      if(no != o)
        itO.Set(no);
      if(no == obj->id && nl == obj->label)
        owned.Append(offset, idx);
      ++itL;
      ++itO;
    });
    }
  label_delta->FinishEncoding();
  id_delta->FinishEncoding();

  step.owned = owned;
  obj->AddStep(step);

  // The undo point holds the label changes, and its payload holds the object
  // id changes and the selection before and after the step
  SelectionState after;
  after.id = obj->id;
  after.k = obj->k;
  after.handle = obj->undo_handle;
  auto payload = std::make_shared<DLSObjectPayload>(this, seg, seg->GetTimePointIndex(), id_delta, before, after);
  seg->StoreUndoPoint(undo_name, label_delta, payload);

  // Let everyone know the segmentation changed
  seg->PixelsModified();
  ids->Modified();
  m_HoverCacheValid = m_SelectedMaskCacheValid = false;
  driver->RecordCurrentLabelUse();
  driver->InvokeEvent(SegmentationChangeEvent());
  return changed;
}

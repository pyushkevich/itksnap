#include "DLSObjectInteractionModel.h"
#include "GlobalUIModel.h"
#include "IRISApplication.h"
#include "GlobalState.h"
#include "UndoDataManager.h"
#include "SNAPEventListenerCallbacks.h"
#include "PaintbrushSettingsModel.h"
#include "PolygonSettingsModel.h"
#include <itkImageRegionConstIteratorWithIndex.h>
#include <algorithm>

// ---------------------------------------------------------------- regions

typedef itk::ImageRegion<3> RegionType;

static RegionType Union(const RegionType &a, const RegionType &b)
{
  return DLSMask::Union(a, b);
}

// Call f(index, offset) for each voxel of a region, in the order of the
// iterators (x fastest), with offsets in the image region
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

// A piece of a row, [x0, x1), and whether the fill has reached it yet
namespace
{
struct RowSegment
{
  itk::IndexValueType x0, x1;
  bool seen;
};
typedef std::vector<RowSegment> RowSegments;
}

// The pieces of a run-length row whose values pass a test, with touching
// pieces joined (a row may have two runs of the same value next to each other)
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

// The pieces that are in both lists (both sorted)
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

// The connected region (6-neighborhood) of a label around a seed, among the
// voxels of no object. A large region (a liver) has millions of voxels but
// only thousands of runs, so we fill a row piece at a time, reading the runs
// of the labels and object ids directly rather than voxel by voxel. The seed
// itself is always in the region, like a flood fill would have it, even if it
// has an object id (of an object that was forgotten)
static DLSMask ConnectedRegion(const LabelImageWrapper::ImageType *labels,
                               const LabelImageWrapper::ObjectIdImageType *ids,
                               const itk::Index<3> &seed, LabelType label)
{
  RegionType full = labels->GetBufferedRegion();
  itk::IndexValueType x_start = full.GetIndex(0), y0 = full.GetIndex(1), z0 = full.GetIndex(2);
  itk::IndexValueType ny = full.GetSize(1), nz = full.GetSize(2);

  // The pieces of each row the region may take, found when the fill first
  // gets to the row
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

  // Start with the piece that has the seed. If the seed has an object id it
  // is in no piece, so it becomes a piece of its own, joined with the ones it
  // touches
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

  // Then the pieces of the rows above, below, in front and behind that
  // overlap a piece along x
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

  // The pieces reached, in the order of the image region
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
  steps.resize(k);
  steps.push_back(step);
  k++;
  extent = Union(extent, step.owned.GetBoundingBox());
}

// ---------------------------------------------------------------- undo

/**
  The undo payload of a step: the change to the object ids, and the selection
  before and after the step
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

  // The selected object is of the active label; picking another label
  // deselects it
  AddListener(parent->GetDriver()->GetGlobalState()->GetDrawingColorLabelModel(),
              ValueChangedEvent(), this, &Self::OnLabelChange);
}

bool DLSObjectInteractionModel::IsActive()
{
  GlobalState *gs = m_Parent->GetDriver()->GetGlobalState();
  std::string model_id;
  if(gs->GetToolbarMode() == PAINTBRUSH_MODE && gs->GetPaintbrushSettings().smart_mode == PAINTBRUSH_DLS)
    model_id = m_Parent->GetPaintbrushSettingsModel()->GetEffectiveDeepLearningPipeline();
  else if(gs->GetToolbarMode() == POLYGON_DRAWING_MODE && m_Parent->GetPolygonSettingsModel()->GetDeepLearningMode())
    model_id = m_Parent->GetPolygonSettingsModel()->GetEffectiveDeepLearningPipeline();
  else
    return false;
  return m_Parent->GetDLSInteractionModel(model_id) == this;
}

void DLSObjectInteractionModel::OnLabelChange()
{
  if(m_RestoringSelection)
    return;
  LabelType active = m_Parent->GetDriver()->GetGlobalState()->GetDrawingColorLabel();
  if(m_Selected && m_Selected->label != active)
    {
    m_Selected = nullptr;
    m_SelectedMaskCacheValid = false;
    this->InvokeEvent(SelectionChangeEvent());
    }
}

void DLSObjectInteractionModel::ForgetObjects()
{
  m_Objects.clear();
  m_Selected = nullptr;
  m_ServerAt.valid = false;
  m_HoverCacheValid = m_SelectedMaskCacheValid = false;
  this->InvokeEvent(SelectionChangeEvent());
}

void DLSObjectInteractionModel::CheckObjectsAreCurrent()
{
  // The objects belong to a segmentation layer and a time point. If that
  // changed, or the layer's object ids are gone (the image was replaced), the
  // objects no longer mean anything. Ids keep counting up, so that new objects
  // never take the id of voxels left from old ones
  LabelImageWrapper *seg = m_Parent->GetDriver()->GetSelectedSegmentationLayer();
  if(!seg)
    {
    if(!m_Objects.empty())
      this->ForgetObjects();
    return;
    }

  bool stale = seg->GetUniqueId() != m_LayerId || seg->GetTimePointIndex() != m_TimePoint;
  if(!stale && !seg->GetObjectIdImage())
    for(const auto &p : m_Objects)
      if(p.second->IsClaimed() && p.second->k > 0)
        stale = true;

  if(stale && !m_Objects.empty())
    this->ForgetObjects();
  m_LayerId = seg->GetUniqueId();
  m_TimePoint = seg->GetTimePointIndex();
}

void DLSObjectInteractionModel::CheckCaches()
{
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

    // An object that hadn't started yet is not selected any more
    if(obj->k == 0 && obj->start.IsEmpty())
      obj = nullptr;
    }

  m_Selected = obj;
  m_HoverCacheValid = m_SelectedMaskCacheValid = false;

  // Undoing back to an object of another label makes its label active, since
  // the selected object is always of the active label
  GlobalState *gs = m_Parent->GetDriver()->GetGlobalState();
  if(obj && obj->label != gs->GetDrawingColorLabel())
    {
    m_RestoringSelection = true;
    gs->SetDrawingColorLabel(obj->label);
    m_RestoringSelection = false;
    }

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

DLSMask DLSObjectInteractionModel::OwnedVoxels(const DLSObject *obj)
{
  LabelImageWrapper *seg = m_Parent->GetDriver()->GetSelectedSegmentationLayer();
  auto *labels = seg->GetImage();
  auto *ids = seg->GetObjectIdImage();
  RegionType full = labels->GetBufferedRegion();
  DLSMask mask(full);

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

const DLSMask *DLSObjectInteractionModel::GetSelectedMask()
{
  this->CheckCaches();
  if(!m_Selected)
    return nullptr;
  if(!m_SelectedMaskCacheValid)
    {
    // An object that has no steps yet is the region it was selected from
    m_SelectedMaskCache = m_Selected->IsClaimed() ? this->OwnedVoxels(m_Selected) : m_Selected->start;
    m_SelectedMaskCacheValid = true;
    }
  return &m_SelectedMaskCache;
}

const DLSObjectInteractionModel::Region *
DLSObjectInteractionModel::GetSelectableAt(const Vector3i &voxel, bool any_label)
{
  this->CheckObjectsAreCurrent();
  this->CheckCaches();
  LabelImageWrapper *seg = m_Parent->GetDriver()->GetSelectedSegmentationLayer();
  if(!seg)
    return nullptr;

  auto *labels = seg->GetImage();
  RegionType full = labels->GetBufferedRegion();
  itk::Index<3> idx = to_itkIndex(voxel);
  if(!full.IsInside(idx))
    return nullptr;

  LabelType label = labels->GetPixel(idx);
  LabelType active = m_Parent->GetDriver()->GetGlobalState()->GetDrawingColorLabel();
  size_t offset = DLSMask::Offset(full, idx);
  if(label == 0 || (!any_label && label != active))
    return nullptr;

  const DLSMask *sel = this->GetSelectedMask();
  if(sel && sel->Contains(offset))
    return nullptr;

  if(m_HoverCacheValid && m_HoverCache.label == label && m_HoverCache.mask.Contains(offset))
    return &m_HoverCache;

  // An object made by the AI brush is selected whole, even if it is in pieces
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
    // Otherwise the connected region of the label (6-neighborhood) among
    // voxels of no object
    m_HoverCache.mask = ConnectedRegion(labels, ids, idx, label);
    m_HoverCache.object_id = 0;
    }

  m_HoverCache.label = label;
  m_HoverCacheValid = true;
  return &m_HoverCache;
}

DLSObject *DLSObjectInteractionModel::NewObject(const DLSMask &start)
{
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
  auto it = m_Objects.find(region.object_id);
  if(region.object_id && it != m_Objects.end() && it->second->label == region.label)
    m_Selected = it->second.get();
  else
    m_Selected = this->NewObject(region.mask);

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
  itk::Index<3> seed_idx = to_itkIndex(it.point);
  size_t seed = DLSMask::Offset(full, seed_idx);

  // Exclude interactions act on the selected object
  if(!it.foreground)
    {
    if(m_Selected)
      return m_LastReason = "exclude: acts on the selection", ADD;
    return m_LastReason = "exclude with nothing selected", DONE;
    }

  if(it.type == AbstractDLSBackend::Prompt::POINT)
    {
    // The pick modifier selects an object of any label, and makes its label
    // active (like picking a label with Ctrl/Cmd+click)
    if(it.pick)
      {
      const Region *r = this->GetSelectableAt(it.point, true);
      if(!r)
        return m_LastReason = "pick on background", DONE;
      Region region = *r;
      if(region.label != active)
        gs->SetDrawingColorLabel(region.label);
      this->Select(region);
      return m_LastReason = "picked an object of label " + std::to_string(region.label), DONE;
      }

    if(in_sel(seed))
      return m_LastReason = "click in the selection", ADD;
    if(it.add && m_Selected)
      return m_LastReason = "add modifier", ADD;

    // A plain click on an object of the active label selects it; inside an
    // object of another label, it places a point (a tumour in the liver)
    if(const Region *r = this->GetSelectableAt(it.point, false))
      {
      Region region = *r;
      this->Select(region);
      return m_LastReason = "click on an object: selected", DONE;
      }
    }
  else
    {
    // A scribble or lasso that starts on another object of the active label
    // works on that object
    if(full.IsInside(seed_idx) && labels->GetPixel(seed_idx) == active && !in_sel(seed))
      {
      if(const Region *r = this->GetSelectableAt(it.point, false))
        {
        Region region = *r;
        this->Select(region);
        return m_LastReason = "stroke starts on another object: selected it", ADD;
        }
      }

    // Otherwise, see what the stroke touches
    bool touches_sel = false;
    itk::Index<3> other;
    bool touches_other = false;
    it.mask.ForEachRun([&](const itk::Index<3> &start, size_t length) {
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

  // It touches no object of the active label
  if(!m_Selected)
    return m_LastReason = "touches no object of the active label, nothing selected", NEW;

  DLSObjectChoiceDelegate::Choice choice =
    m_ChoiceDelegate ? m_ChoiceDelegate->AskAddOrNew(this, it) : DLSObjectChoiceDelegate::ADD;
  if(choice == DLSObjectChoiceDelegate::ADD)
    return m_LastReason = "touches no object of the active label: asked, add", ADD;
  if(choice == DLSObjectChoiceDelegate::NEW)
    return m_LastReason = "touches no object of the active label: asked, new", NEW;
  m_Cancelled = true;
  return m_LastReason = "touches no object of the active label: asked, cancelled", DONE;
}

bool DLSObjectInteractionModel::CanPaintOver(LabelType old_label) const
{
  // The same rule as SegmentationUpdateIterator::PaintLabel
  DrawOverFilter dof = m_Parent->GetDriver()->GetGlobalState()->GetDrawOverFilter();
  return dof.CoverageMode == PAINT_OVER_ALL ||
         (dof.CoverageMode == PAINT_OVER_ONE && old_label == dof.DrawOverLabel) ||
         (dof.CoverageMode == PAINT_OVER_VISIBLE && old_label != 0);
}

void DLSObjectInteractionModel::SyncServer(DLSObject *obj)
{
  unsigned long generation = m_Backend->GetStateGeneration();
  if(m_ServerAt.valid && m_ServerAt.id == obj->id && m_ServerAt.k == obj->k &&
     m_ServerAt.generation == generation)
    return;

  // The server's mask at step k, and the prompts that led to it
  const DLSMask &mask = obj->k > 0 ? obj->steps[obj->k - 1].server : obj->start;
  std::vector<AbstractDLSBackend::Prompt> prompts;
  for(unsigned int i = 0; i < obj->k; i++)
    {
    const DLSObject::Step &step = obj->steps[i];
    if(!step.has_prompt)
      continue;
    AbstractDLSBackend::Prompt p;
    p.type = step.prompt.type;
    p.point = step.prompt.point;
    p.foreground = step.prompt.foreground;
    p.mask = step.prompt.mask;
    prompts.push_back(p);
    }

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

  this->CheckObjectsAreCurrent();
  m_LastReason.clear();
  m_Cancelled = false;

  // The selected object is of the active label
  LabelType active = m_Parent->GetDriver()->GetGlobalState()->GetDrawingColorLabel();
  if(m_Selected && m_Selected->label != active)
    m_Selected = nullptr;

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
    // The undo state is the one before the new object, so that undo
    // selects again what was selected then
    before = this->CurrentSelection();
    obj = m_Selected = this->NewObject(DLSMask());
    }
  else
    {
    // A manual edit (or another object) may have changed the object since
    // its last step: that becomes a step of its own, so the model sees it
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
  AbstractDLSBackend::Prompt prompt;
  prompt.type = it.type;
  prompt.point = it.point;
  prompt.mask = it.mask;
  prompt.foreground = it.foreground;

  // The server may have ended our session (it keeps only a few): then the
  // backend starts a new one, and we put the object's state back and try again
  DLSMask result;
  for(int attempt = 0; ; attempt++)
    {
    try
      {
      m_Backend->Prepare();
      this->SyncServer(obj);
      m_ServerAt.valid = false;
      result = m_Backend->Interact(prompt);
      break;
      }
    catch(AbstractDLSBackend::SessionLostException &)
      {
      m_ServerAt.valid = false;
      if(attempt > 0)
        throw;
      }
    }

  DLSObject::Step step;
  step.has_prompt = true;
  step.prompt.type = it.type;
  step.prompt.point = it.point;
  step.prompt.foreground = it.foreground;
  if(it.type != AbstractDLSBackend::Prompt::POINT)
    step.prompt.mask = it.mask;

  const char *name = it.type == AbstractDLSBackend::Prompt::POINT    ? "Deep learning point interaction"
                     : it.type == AbstractDLSBackend::Prompt::SCRIBBLE ? "Deep learning scribble interaction"
                                                                       : "Deep learning lasso interaction";
  size_t changed = this->ApplyResult(obj, result, step, name, before);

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

  // Only the region of the result and of the object can change
  RegionType region = Union(step.server.GetBoundingBox(), obj->extent);
  region = Union(region, obj->start.GetBoundingBox());
  if(!region.Crop(full))
    region = RegionType(full.GetIndex(), {{ 0, 0, 0 }});

  auto *label_delta = new LabelImageWrapper::UndoManagerDelta();
  auto *id_delta = new LabelImageWrapper::ObjectIdDelta();
  label_delta->SetRegion(region);
  id_delta->SetRegion(region);
  DLSMask owned(full);
  size_t changed = 0;

  // The result is read a row of the region at a time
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

      // The object's voxels, including the region it was selected from, which
      // it takes with its first step
      bool mine = (o == obj->id && l == obj->label) ||
                  (!claimed && o == 0 && l == obj->label && obj->start.Contains(offset));
      if(mine)
        no = obj->id;

      if(res[idx[0] - region.GetIndex(0)])
        {
        // Add the voxel, unless it has the label already (it belongs to
        // another object, and objects never merge) or may not be painted over
        if(!mine && l != obj->label && this->CanPaintOver(l))
          {
          if(l || o)
            obj->under[offset] = std::make_pair(l, o);
          nl = obj->label;
          no = obj->id;
          }
        }
      else if(mine)
        {
        // Give the voxel back to what it was before the object took it
        auto u = obj->under.find(offset);
        nl = u == obj->under.end() ? 0 : u->second.first;
        no = u == obj->under.end() ? 0 : u->second.second;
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

  SelectionState after;
  after.id = obj->id;
  after.k = obj->k;
  auto payload = std::make_shared<DLSObjectPayload>(this, seg, seg->GetTimePointIndex(), id_delta, before, after);
  seg->StoreUndoPoint(undo_name, label_delta, payload);

  seg->PixelsModified();
  ids->Modified();
  m_HoverCacheValid = m_SelectedMaskCacheValid = false;
  driver->RecordCurrentLabelUse();
  driver->InvokeEvent(SegmentationChangeEvent());
  return changed;
}

#include "PaintbrushModel.h"
#include "GenericSliceModel.h"
#include "GlobalState.h"
#include "GlobalUIModel.h"
#include "IRISApplication.h"
#include "GenericImageData.h"
#include "SegmentationUpdateIterator.h"
#include "BrushWatershedPipeline.hxx"
#include "DeepLearningSegmentationModel.h"
#include "DLSObjectInteractionModel.h"
#include "PaintbrushSettingsModel.h"
#include "IRISException.h"


PaintbrushModel::PaintbrushModel()
{
  m_ReverseMode = false;
  m_Watershed = new BrushWatershedPipeline();
  m_ContextLayerId = (unsigned long)-1;
  m_IsEngaged = false;
}

PaintbrushModel::~PaintbrushModel() { delete m_Watershed; }

Vector3d
PaintbrushModel::ComputeOffset()
{
  // Get the paintbrush properties
  PaintbrushSettings pbs = GetEffectivePaintbrushSettings();

  Vector3d offset(0.0);
  if (fmod(pbs.radius, 1.0) == 0)
  {
    offset.fill(0.5);
    offset(m_Parent->GetSliceDirectionInImageSpace()) = 0.0;
  }

  return offset;
}

void
PaintbrushModel::ComputeMousePosition(const Vector3d &xSlice)
{
  // Only when an image is loaded
  if (!m_Parent->GetDriver()->IsMainImageLoaded())
    return;

  // Get the paintbrush properties
  PaintbrushSettings pbs = m_Parent->GetDriver()->GetGlobalState()->GetPaintbrushSettings();

  // Compute the new cross-hairs position in image space
  Vector3d xCross = m_Parent->MapSliceToImage(xSlice);

  // Round the cross-hairs position down to integer
  Vector3i xCrossInteger = to_int(xCross + ComputeOffset());

  // Make sure that the cross-hairs position is within bounds by clamping
  // it to image dimensions
  auto seg_region = m_Parent->GetDriver()->GetCurrentImageData()->GetReferenceSpaceImageRegion();
  auto newpos = xCrossInteger.clamp(seg_region.GetIndex(), seg_region.GetUpperIndex());

  // If the current slice is outside the reference space, there is nowhere
  // valid to paint - hide the brush instead of using the clamped (wrong) slice
  int axis = (int) m_Parent->GetSliceDirectionInImageSpace();
  if (newpos[axis] != xCrossInteger[axis])
  {
    if (m_MouseInside)
    {
      m_MouseInside = false;
      InvokeEvent(PaintbrushMovedEvent());
    }
    return;
  }

  if (newpos != m_MousePosition || m_MouseInside == false)
  {
    m_MousePosition = newpos;
    m_MouseInside = true;
    InvokeEvent(PaintbrushMovedEvent());
  }
}

bool
PaintbrushModel::HasMainImageTransformed()
{
  return m_Parent->GetDriver()->GetCurrentImageData()->IsFreeRotation();
}

bool
PaintbrushModel::TestInside(const Vector2d &x, const PaintbrushSettings &ps)
{
  return this->TestInside(Vector3d(x(0), x(1), 0.0), ps);
}


// TODO: make this faster by precomputing all the repeated quantities. The inside
// check should take a lot less time!
bool
PaintbrushModel::TestInside(const Vector3d &x, const PaintbrushSettings &ps)
{
  // Determine how to scale the voxels
  Vector3d xTest = x;
  if (ps.isotropic)
  {
    const Vector3d &spacing = m_Parent->GetReferenceSpaceSpacing();
    double          xMinVoxelDim = spacing.min_value();
    xTest(0) *= spacing(0) / xMinVoxelDim;
    xTest(1) *= spacing(1) / xMinVoxelDim;
    xTest(2) *= spacing(2) / xMinVoxelDim;
  }

  // Test inside/outside
  if (ps.shape == PAINTBRUSH_ROUND)
  {
    return xTest.squared_magnitude() <= (ps.radius - 0.25) * (ps.radius - 0.25);
  }
  else
  {
    return xTest.inf_norm() <= ps.radius - 0.25;
  }
}

bool
PaintbrushModel ::ProcessPushEvent(const Vector3d &xSlice, const Vector2ui &gridCell, bool reverse_mode)
{
  // Get the paintbrush properties (TODO: should we own them?)
  PaintbrushSettings pbs = m_Parent->GetDriver()->GetGlobalState()->GetPaintbrushSettings();

  // Store the unique ID of the layer in context
  ImageWrapperBase *layer = m_Parent->GetLayerForNthTile(gridCell[0], gridCell[1]);
  if (layer)
  {
    // Set the layer
    m_ContextLayerId = layer->GetUniqueId();
    m_IsEngaged = true;

    // Compute the mouse position
    ComputeMousePosition(xSlice);

    // The current slice may be outside the reference space (e.g. the active
    // segmentation defines a reference space that doesn't cover this slice)
    if (!m_MouseInside)
    {
      m_IsEngaged = false;
      throw IRISWarning("Warning: Cannot paint here."
                         "The current slice is outside the bounds of the "
                         "segmentation image, so this location cannot be painted.");
    }

    // Remember where the press was: a stroke starting on an object of the AI
    // brush works on that object
    m_PressPosition = m_MousePosition;
    m_DLSStroke.clear();

    // Check if the right button was pressed
    ApplyBrush(reverse_mode, false, false);

    // Store the reverse mode
    m_ReverseMode = reverse_mode;

    // Store this as the last apply position
    m_LastApplyX = xSlice;

    // Eat the event unless cursor chasing is enabled
    return pbs.chase ? 0 : 1;
  }
  else
  {
    m_ContextLayerId = (unsigned long)-1;
    m_IsEngaged = false;
    return 0;
  }
}

bool
PaintbrushModel ::ProcessDragEvent(const Vector3d &xSlice,
                                   const Vector3d &xSliceLast,
                                   double          pixelsMoved,
                                   bool            release)
{
  PaintbrushSettings pbs = GetEffectivePaintbrushSettings();

  if (m_IsEngaged)
  {
    // To avoid reentry on mouse movement, clear m_IsEngaged before calling processing task
    if(release)
      m_IsEngaged = false;

    // The behavior is different for 'fast' regular brushes and adaptive brush. For the
    // adaptive brush, dragging is disabled.
    if (pbs.smart_mode != PAINTBRUSH_WATERSHED || m_ReverseMode)
    {
      // See how much we have moved since the last event. If we moved more than
      // the value of the radius, we interpolate the path and place brush strokes
      // along the path
      if (pixelsMoved > pbs.radius)
      {
        // Break up the path into steps
        size_t nSteps = (int)ceil(pixelsMoved / pbs.radius);
        for (size_t i = 0; i < nSteps; i++)
        {
          double   t = (1.0 + i) / nSteps;
          Vector3d X = t * m_LastApplyX + (1.0 - t) * xSlice;
          ComputeMousePosition(X);
          ApplyBrush(m_ReverseMode, true, i == nSteps-1 ? release : false);
        }
        // After interpolation loop, cursor is left at m_LastApplyX (old position).
        // Reset cursor to the actual current mouse position so it doesn't visually
        // lag behind the drawn stroke.
        ComputeMousePosition(xSlice);
      }
      else
      {
        // Find the pixel under the mouse
        ComputeMousePosition(xSlice);

        // Scan convert the points into the slice
        ApplyBrush(m_ReverseMode, true, release);
      }

      // Store this as the last apply position
      m_LastApplyX = xSlice;
    }

    // If the mouse is being released, we need to commit the drawing
    if (release)
    {
      // Commit the drawing
      CommitDrawing();
      m_ContextLayerId = (unsigned long)-1;
    }

    // Eat the event unless cursor chasing is enabled
    return pbs.chase ? 0 : 1;
  }

  else
    return 0;
}

bool
PaintbrushModel::ProcessMouseMoveEvent(const Vector3d &xSlice)
{
  ComputeMousePosition(xSlice);
  return true;
}


bool
PaintbrushModel::ProcessMouseLeaveEvent()
{
  m_MouseInside = false;
  InvokeEvent(PaintbrushMovedEvent());
  return true;
}

#include "UndoDataManager.h"

void
PaintbrushModel::CommitDrawing()
{
  IRISApplication   *driver = m_Parent->GetDriver();
  GlobalState       *gs = driver->GetGlobalState();
  PaintbrushSettings pbs = gs->GetPaintbrushSettings();
  LabelImageWrapper *seg = driver->GetSelectedSegmentationLayer();

  // Handle the deep learning case. Deep learning interactions are along the
  // slice axes, so in free rotation mode the stroke is kept as drawn (the
  // deep learning mode button is disabled in this case)
  if (DLSInteractionModel *dls = this->GetActiveDLSInteractionModel())
  {
    std::string pipeline_id =
      m_Parent->GetParentUI()->GetPaintbrushSettingsModel()->GetEffectiveDeepLearningPipeline();
    auto dl_model_props =
      m_Parent->GetParentUI()->GetDeepLearningSegmentationModel()->GetRemotePipelines()[pipeline_id];

    // Take back what we just drew. The prompt is the whole stroke, though, and
    // not just what was painted: a stroke that starts in the selected object
    // touches it, even though it painted nothing there
    DLSInteractionModel::Interaction it;
    DLSInteractionModel::CaptureLastDrawing(seg, gs->GetDrawingColorLabel(), it);
    it.prompt.mask = DLSMask::FromOffsets(seg->GetImage()->GetBufferedRegion(), m_DLSStroke);
    it.prompt.foreground = !m_ReverseMode;
    it.drawing = it.prompt.mask;
    size_t n_voxels = it.prompt.mask.GetCount();
    m_DLSStroke.clear();
    if (n_voxels == 0)
      return;

    // A single voxel is a point interaction; so is any stroke if the model
    // does not support scribble interactions, although in this case, we might
    // want to consider sending a multi-point interaction. A scribble starts
    // where the button was pressed
    bool is_point = (n_voxels <= 1 && m_MouseInside) || !dl_model_props.supports_scribble;

    it.model_id = pipeline_id;
    it.layer = driver->GetCurrentImageData()->GetMain();
    it.axis = m_Parent->GetId();
    it.add = m_AddModifier;
    if (is_point)
    {
      it.prompt.type = AbstractDLSBackend::Prompt::POINT;
      it.prompt.point = m_MousePosition;
      it.prompt.mask = DLSMask();
    }
    else
    {
      it.prompt.type = AbstractDLSBackend::Prompt::SCRIBBLE;
      it.prompt.point = m_PressPosition;
    }

    // The interaction model applies the result and stores the undo point
    dls->Interact(it);
    return;
  }

  // We need to commit the drawing
  driver->GetSelectedSegmentationLayer()->StoreUndoPoint("Drawing with paintbrush");
  driver->RecordCurrentLabelUse();

  // TODO: this is ugly. The code for applying a brush should really be
  // placed in the IRISApplication.
  driver->InvokeEvent(SegmentationChangeEvent());
}

DLSInteractionModel *
PaintbrushModel::GetActiveDLSInteractionModel()
{
  PaintbrushSettings pbs = m_Parent->GetDriver()->GetGlobalState()->GetPaintbrushSettings();
  if (pbs.smart_mode != PAINTBRUSH_DLS || HasMainImageTransformed())
    return nullptr;

  auto *ui = m_Parent->GetParentUI();
  return ui->GetDLSInteractionModel(ui->GetPaintbrushSettingsModel()->GetEffectiveDeepLearningPipeline());
}

void
PaintbrushModel::SetPickModifier(bool value)
{
  if (value != m_PickModifier)
  {
    m_PickModifier = value;
    InvokeEvent(PaintbrushMovedEvent());
  }
}

const DLSMask *
PaintbrushModel::GetDLSHoverMask()
{
  GlobalState *gs = m_Parent->GetDriver()->GetGlobalState();
  if (!m_MouseInside || gs->GetToolbarMode() != PAINTBRUSH_MODE)
    return nullptr;

  // Nothing is highlighted while a stroke is being drawn (its voxels would
  // show up as a new object under the mouse) or the server works on a click
  if (m_IsEngaged)
    return nullptr;
  DLSInteractionModel *dls = this->GetActiveDLSInteractionModel();
  if (!dls || !dls->UsesObjects() || dls->IsInteractionInProgress())
    return nullptr;

  auto *objects = m_Parent->GetParentUI()->GetDLSObjectInteractionModel();
  const auto *region = objects->GetSelectableAt(m_MousePosition, m_PickModifier);
  return region ? &region->mask : nullptr;
}

bool
PaintbrushModel::PickDLSObject(const Vector3d &xSlice)
{
  DLSInteractionModel *dls = this->GetActiveDLSInteractionModel();
  if (!dls || !dls->UsesObjects())
    return false;

  ComputeMousePosition(xSlice);
  if (!m_MouseInside)
    return true;

  DLSInteractionModel::Interaction it;
  it.model_id = m_Parent->GetParentUI()->GetPaintbrushSettingsModel()->GetEffectiveDeepLearningPipeline();
  it.layer = m_Parent->GetDriver()->GetCurrentImageData()->GetMain();
  it.axis = m_Parent->GetId();
  it.prompt.point = m_MousePosition;
  it.pick = true;
  dls->Interact(it);
  return true;
}

void
PaintbrushModel::AcceptAtCursor()
{
  IRISApplication *driver = m_Parent->GetDriver();

  Vector3i cursor = driver->GetCursorPosition();
  if (!m_Parent->IsSliceInReferenceSpace(cursor))
  {
    throw IRISWarning("Warning: Cannot paint here."
                       "The current slice is outside the bounds of the "
                       "segmentation image, so this location cannot be painted.");
  }

  m_MousePosition = cursor;
  m_MouseInside = true;
  m_DLSStroke.clear();
  ApplyBrush(false, true, true);
  CommitDrawing();
}

bool
PaintbrushModel::ApplyBrush(bool reverse_mode, bool dragging, bool release)
{
  // The slice may have moved outside the reference space mid-drag; in that
  // case ComputeMousePosition() already cleared m_MouseInside. Silently skip
  // painting here rather than clamping to the nearest valid slice (the
  // initial push already warns about this - see ProcessPushEvent)
  if (!m_MouseInside)
    return false;

  if (HasMainImageTransformed())
    return ApplyBrushByPolygonRasterization(reverse_mode, dragging);

  // Get the global objects
  IRISApplication  *driver = m_Parent->GetDriver();
  GlobalState      *gs = driver->GetGlobalState();
  GenericImageData *gid = driver->GetCurrentImageData();

  // Get the segmentation image
  LabelImageWrapper *imgLabel = driver->GetSelectedSegmentationLayer();

  // Get the paint properties
  LabelType      drawing_color = gs->GetDrawingColorLabel();
  DrawOverFilter drawover = gs->GetDrawOverFilter();

  // Get the paintbrush properties
  PaintbrushSettings pbs = GetEffectivePaintbrushSettings();

  // Whether watershed filter is used (adaptive brush)
  bool flagWatershed = (pbs.smart_mode == PAINTBRUSH_WATERSHED && (!reverse_mode) && (!dragging));

  // The watersheds are computed on the voxels of an image layer, which must be
  // on the same grid as the segmentation. Use the layer being painted on if it
  // is, else the main image. If neither is (e.g. the active segmentation has a
  // different geometry), paint with the plain brush instead.
  ImageWrapperBase *watershed_layer = nullptr;
  if (flagWatershed)
  {
    watershed_layer = gid->FindLayer(m_ContextLayerId, false);
    if (!watershed_layer || !watershed_layer->ImageGridMatchesReferenceSpace())
      watershed_layer = gid->GetMain();
    if (!watershed_layer->ImageGridMatchesReferenceSpace())
      watershed_layer = nullptr;
    flagWatershed = (watershed_layer != nullptr);
  }

  // Define a region of interest
  LabelImageWrapper::ImageType::RegionType xTestRegion;
  for (size_t i = 0; i < 3; i++)
  {
    if (i != imgLabel->GetDisplaySliceImageAxis(m_Parent->GetId()) || pbs.volumetric)
    {
      // For watersheds, the radius must be > 2
      double rad = (flagWatershed && pbs.radius < 1.5) ? 1.5 : pbs.radius;
      xTestRegion.SetIndex(i, (long)(m_MousePosition(i) - rad)); // + 1);
      xTestRegion.SetSize(i, (long)(2 * rad + 1));               // - 1);
    }
    else
    {
      xTestRegion.SetIndex(i, m_MousePosition(i));
      xTestRegion.SetSize(i, 1);
    }
  }

  // Crop the region by the buffered region
  xTestRegion.Crop(imgLabel->GetImage()->GetBufferedRegion());

  // Special code for Watershed brush
  if (flagWatershed)
  {
    // Obtain a cast to float pipeline from the layer chosen above
    // TODO: this causes repeated memory allocation - should probably create when entering mode
    auto *img_source =
      watershed_layer->CreateCastToFloatPipeline("WatershedBrush", this->m_Parent->GetId());

    // Precompute the watersheds. ITK's watershed filter throws when the region
    // has a single basin (e.g., the image is constant under the brush). Such a
    // region is all one watershed, so paint the whole brush.
    try
    {
      m_Watershed->PrecomputeWatersheds(img_source,
                                        driver->GetSelectedSegmentationLayer()->GetImage(),
                                        xTestRegion,
                                        to_itkIndex(m_MousePosition),
                                        pbs.watershed.smooth_iterations);

      m_Watershed->RecomputeWatersheds(pbs.watershed.level);
    }
    catch (itk::ExceptionObject &)
    {
      flagWatershed = false;
    }

    // Release the casting pipeline
    watershed_layer->ReleaseInternalPipeline("WatershedBrush", this->m_Parent->GetId());
  }

  // Shift vector (different depending on whether the brush has odd/even diameter
  Vector3d offset = ComputeOffset();

  // Iterate over the region using
  SegmentationUpdateIterator it_update(imgLabel, xTestRegion, drawing_color, drawover);

  for (; !it_update.IsAtEnd(); ++it_update)
  {
    SegmentationUpdateIterator::IndexType idx = it_update.GetIndex();

    Vector3d xDelta = offset + to_double(idx) - to_double(m_MousePosition);
    Vector3d xDeltaSliceSpace =
      to_double(m_Parent->GetImageToDisplayTransform()->TransformVector(xDelta));

    // Check if the pixel is inside
    if (!TestInside(xDeltaSliceSpace, pbs))
      continue;

    // Check if the pixel is in the watershed
    if (flagWatershed)
    {
      LabelImageWrapper::ImageType::IndexType idxoff;
      for (unsigned int i = 0; i < 3; i++)
        idxoff[i] = idx.GetIndex()[i] - xTestRegion.GetIndex().GetIndex()[i];

      if (!m_Watershed->IsPixelInSegmentation(idxoff))
        continue;
    }

    // The AI brush remembers every voxel of the stroke, painted or not
    if (pbs.smart_mode == PAINTBRUSH_DLS)
      m_DLSStroke.push_back(DLSMask::Offset(imgLabel->GetImage()->GetBufferedRegion(), idx));

    // Paint the pixel
    if (reverse_mode)
      it_update.PaintAsBackground();
    else
      it_update.PaintAsForeground();
  }

  // Finalize the iteration
  if (!it_update.Finalize())
    return false;

  // Send the delta for undo
  imgLabel->StoreIntermediateUndoDelta(it_update.RelinquishDelta());

  // Changes were made
  return true;
}

PaintbrushSettings
PaintbrushModel::GetEffectivePaintbrushSettings()
{
  // Get the settings from global state
  PaintbrushSettings pbs = m_Parent->GetDriver()->GetGlobalState()->GetPaintbrushSettings();

  // Override the brush width when using deep learning mode
  pbs.radius = (pbs.smart_mode == PAINTBRUSH_DLS) ? 0.5 : pbs.radius;

  return pbs;
}


Vector3d
PaintbrushModel::GetCenterOfPaintbrushInSliceSpace()
{
  PaintbrushSettings pbs = GetEffectivePaintbrushSettings();

  if (fmod(pbs.radius, 1.0) == 0)
    return m_Parent->MapImageToSlice(to_double(m_MousePosition));
  else
    return m_Parent->MapImageToSlice(to_double(m_MousePosition) + Vector3d(0.5));
}

bool
PaintbrushModel ::ApplyBrushByPolygonRasterization(bool reverse_mode, bool dragging)
{
  // build 2d vertices
  std::vector<Vector2d> vts2d = GetBrushOutline();
  Vector3d              ctr = GetCenterOfPaintbrushInSliceSpace();

  for (auto &v : vts2d)
  {
    v[0] += ctr[0];
    v[1] += ctr[1];
  }

  // run voxelization code
  m_Parent->Voxelize2DPolygonToSegmentationSlice(
    vts2d, "Oblique Paintbrush Update", false, reverse_mode);
  return true;
}

void
PaintbrushModel::InsertWithCollinearCheck(const Vector2d &head)
{
  Vector2d      a, b;
  int           n = m_BrushOutline.size();

  // Do not insert the same point twice
  if (n > 0)
  {
    b = m_BrushOutline[n - 1];
    if (fabs(b[0] - head[0]) < 1e-4 && fabs(b[1] - head[1]) < 1e-4)
      return;

    // Do not insert collinear points
    if (n > 1)
    {
      a = m_BrushOutline[n - 2];
      double v = (b[0] - a[0]) * (head[1] - a[1]) - (b[1] - a[1]) * (head[0] - a[0]);
      if (fabs(v) < 1.e-4)
      {
        m_BrushOutline[n - 1] = head;
        return;
      }
    }
  }

  // Safe to append point
  m_BrushOutline.push_back(head);
}

const std::vector<Vector2d> &
PaintbrushModel::GetBrushOutline()
{
  // Get the current properties
  PaintbrushSettings ps = GetEffectivePaintbrushSettings();
  Vector3d           spref = m_Parent->GetDriver()->GetCurrentImageData()->GetReferenceSpaceSpacing();

  // Check if the cached outline can be used
  if (m_BrushOutline.size() && spref == m_BrushOutlineSpacing &&
      ps.radius == m_BrushOutlineSettings.radius && ps.isotropic == m_BrushOutlineSettings.isotropic &&
      ps.shape == m_BrushOutlineSettings.shape && ps.volumetric == m_BrushOutlineSettings.volumetric)
    return m_BrushOutline;

  // Cache the current settings
  m_BrushOutlineSettings = ps;
  m_BrushOutlineSpacing = spref;

  // Create the new walk
  m_BrushOutline.clear();

  // This is a simple 2D marching algorithm. At any given state of the
  // marching, there is a 'tail' and a 'head' of an arrow. To the right
  // of the arrow is a voxel that's inside the brush and to the left a
  // voxel that's outside. Depending on the two voxels that are
  // ahead of the arrow to the left and right (in in, in out, out out)
  // at the next step the arrow turns right, continues straight or turns
  // left. This goes on until convergence

  // Initialize the marching. This requires constructing the first arrow
  // and marching it to the left until it is between out and in voxels.
  // If the brush has even diameter, the arrow is from (0,0) to (1,0). If
  // the brush has odd diameter (center at voxel center) then the arrow
  // is from (-0.5, -0.5) to (-0.5, 0.5)
  Vector2d xTail, xHead;
  if (fmod(ps.radius, 1.0) == 0)
  {
    xTail = Vector2d(0.0, 0.0);
    xHead = Vector2d(0.0, 1.0);
  }
  else
  {
    xTail = Vector2d(-0.5, -0.5);
    xHead = Vector2d(-0.5, 0.5);
  }

  // Shift the arrow to the left until it is in position
  while (TestInside(Vector2d(xTail(0) - 0.5, xTail(1) + 0.5), ps))
  {
    xTail(0) -= 1.0;
    xHead(0) -= 1.0;
  }

  // Record the starting point, which is the current tail. Once the head
  // returns to the starting point, the loop is done
  Vector2d xStart = xTail;

  // Add the first vertex
  InsertWithCollinearCheck(xStart);

  // Do the loop
  size_t n = 0;
  while ((xHead - xStart).squared_magnitude() > 0.01 && (++n) < 10000)
  {
    // Add the current head to the loop
    InsertWithCollinearCheck(xHead);

    // Check the voxels ahead to the right and left
    Vector2d xStep = xHead - xTail;
    Vector2d xLeft(-xStep(1), xStep(0));
    Vector2d xRight(xStep(1), -xStep(0));
    bool     il = TestInside(xHead + 0.5 * (xStep + xLeft), ps);
    bool     ir = TestInside(xHead + 0.5 * (xStep + xRight), ps);

    // Update the tail
    xTail = xHead;

    // Decide which way to go
    if (il && ir)
      xHead += xLeft;
    else if (!il && ir)
      xHead += xStep;
    else if (!il && !ir)
      xHead += xRight;
    else
      assert(0);
  }

  // Add the last vertex
  InsertWithCollinearCheck(xStart);

  return m_BrushOutline;
}

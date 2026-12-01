/*=========================================================================

  Program:   ITK-SNAP
  Module:    $RCSfile: Filename.cxx,v $
  Language:  C++
  Date:      $Date: 2010/10/18 11:25:44 $
  Version:   $Revision: 1.12 $
  Copyright (c) 2011 Paul A. Yushkevich

  This file is part of ITK-SNAP

  ITK-SNAP is free software: you can redistribute it and/or modify
  it under the terms of the GNU General Public License as published by
  the Free Software Foundation, either version 3 of the License, or
  (at your option) any later version.

  This program is distributed in the hope that it will be useful,
  but WITHOUT ANY WARRANTY; without even the implied warranty of
  MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE.  See the
  GNU General Public License for more details.

  You should have received a copy of the GNU General Public License
  along with this program.  If not, see <http://www.gnu.org/licenses/>.

=========================================================================*/

#include <GenericSliceModel.h>
#include <GlobalUIModel.h>
#include <IRISException.h>
#include <IRISApplication.h>
#include <GenericImageData.h>
#include <SNAPAppearanceSettings.h>
#include <DisplayLayoutModel.h>
#include <vtkContourTriangulator.h>
#include "DeformationGridModel.h"
#include "DrawTriangles.h"

#include <itkImage.h>
#include <itkImageRegionIteratorWithIndex.h>

GenericSliceModel::GenericSliceModel()
{
  // Copy parent pointers
  m_ParentUI = NULL;
  m_Driver = NULL;

  // Set the window ID
  m_Id = -1;

  // Initalize the margin
  m_Margin = 2;

  // Initialize the zoom management
  m_ManagedZoom = false;

  // The slice is not yet initialized
  m_SliceInitialized = false;

  // Viewport size reporter is NULL
  m_SizeReporter = NULL;

  // Create submodels
  m_SliceIndexModel = wrapGetterSetterPairAsProperty(
        this,
        &Self::GetSliceIndexValueAndDomain,
        &Self::SetSlideIndexValue);

  m_CurrentComponentInSelectedLayerModel =
      wrapGetterSetterPairAsProperty(
        this,
        &Self::GetCurrentComponentInSelectedLayerValueAndDomain,
        &Self::SetCurrentComponentInSelectedLayerValue);

  m_SliceIndexTextModel = wrapGetterSetterPairAsProperty(
        this,
        &Self::GetSliceIndexTextValue);

  // Nothing is hovered over
  m_HoveredImageLayerIdModel = NewSimpleConcreteProperty(-1ul);
  m_HoveredImageIsThumbnailModel = NewSimpleConcreteProperty(false);

  m_ImageToDisplayTransform = ImageCoordinateTransform::New();
  m_DisplayToImageTransform = ImageCoordinateTransform::New();
  m_DisplayToAnatomyTransform = ImageCoordinateTransform::New();
}

void GenericSliceModel::Initialize(GlobalUIModel *model, int index)
{
  // Copy parent pointers
  m_ParentUI = model;
  m_Driver = model->GetDriver();

  // Set the window ID
  m_Id = index;

  // The slice is not yet initialized
  m_SliceInitialized = false;

  // Listen to events that require action from this object
  Rebroadcast(m_Driver, LayerChangeEvent(), ModelUpdateEvent());
  Rebroadcast(m_Driver, WrapperPhysicalExtentsChangeEvent(), ModelUpdateEvent());

  // Listen to changes in the layout of the slice view into cells. When
  // this change occurs, we have to modify the size of the slice views
  DisplayLayoutModel *dlm = m_ParentUI->GetDisplayLayoutModel();
  Rebroadcast(dlm, DisplayLayoutModel::LayerLayoutChangeEvent(), ModelUpdateEvent());

  // Listen to changes in the display settings (e.g., the zoom thumbnail size),
  // which can be edited in the preferences dialog while the views are shown
  Rebroadcast(m_ParentUI->GetGlobalDisplaySettings(), ChildPropertyChangedEvent(), ModelUpdateEvent());

  // Listen to cursor update events and rebroadcast them for the child model
  m_SliceIndexModel->Rebroadcast(m_Driver, CursorUpdateEvent(), ValueChangedEvent());

  // The range of the slice index is the extent of the scene, which changes
  // with the reference space (active segmentation) and with the layers. The
  // slice text depends on the same things.
  m_SliceIndexModel->Rebroadcast(m_Driver, ReferenceSpaceGeometryChangeEvent(), DomainChangedEvent());
  m_SliceIndexModel->Rebroadcast(m_Driver, LayerChangeEvent(), DomainChangedEvent());
  m_SliceIndexModel->Rebroadcast(m_Driver, WrapperPhysicalExtentsChangeEvent(), DomainChangedEvent());
  m_SliceIndexTextModel->Rebroadcast(m_Driver, CursorUpdateEvent(), ValueChangedEvent());
  m_SliceIndexTextModel->Rebroadcast(m_Driver, ReferenceSpaceGeometryChangeEvent(), ValueChangedEvent());
  m_SliceIndexTextModel->Rebroadcast(m_Driver, LayerChangeEvent(), ValueChangedEvent());
  m_SliceIndexTextModel->Rebroadcast(m_Driver, WrapperPhysicalExtentsChangeEvent(), ValueChangedEvent());

  // Also rebroadcast the cursor change events as a model update event
  Rebroadcast(m_Driver, CursorUpdateEvent(), ModelUpdateEvent());

  // Rebroadcast our own zoom/map events as model update events
  Rebroadcast(this, SliceModelGeometryChangeEvent(), ModelUpdateEvent());

  // Also listen for changes in the selected layer
  AbstractSimpleULongProperty *selLayerModel = m_Driver->GetGlobalState()->GetSelectedLayerIdModel();
  Rebroadcast(selLayerModel, ValueChangedEvent(), ModelUpdateEvent());

  AbstractSimpleULongProperty *selSegLayerModel = m_Driver->GetGlobalState()->GetSelectedSegmentationLayerIdModel();
  Rebroadcast(selSegLayerModel, ValueChangedEvent(), ModelUpdateEvent());


  // The current component in selected layer model depends both on the selected model
  // and on the layer metadata changes
  m_CurrentComponentInSelectedLayerModel->Rebroadcast(selLayerModel, ValueChangedEvent(), DomainChangedEvent());
  m_CurrentComponentInSelectedLayerModel->Rebroadcast(m_Driver, WrapperMetadataChangeEvent(), DomainChangedEvent());
  m_CurrentComponentInSelectedLayerModel->Rebroadcast(model, LayerChangeEvent(), DomainChangedEvent());
}

void GenericSliceModel
::SetSizeReporter(ViewportSizeReporter *reporter)
{
  m_SizeReporter = reporter;

  // Rebroadcast the events from the reporter downstream to force an update
  Rebroadcast(m_SizeReporter,
              ViewportSizeReporter::ViewportResizeEvent(),
              ModelUpdateEvent());

  // We also rebroadcast as a special type of event that the slice coordinator
  // is going to listen to
  Rebroadcast(m_SizeReporter,
              ViewportSizeReporter::ViewportResizeEvent(),
              ViewportResizeEvent());
}


void
GenericSliceModel::OnUpdate()
{
  // Layer added/removed/replaced: full reinit, including zoom
  if (m_EventBucket->HasEvent(LayerChangeEvent()))
  {
    this->InitializeSlice(m_Driver->GetCurrentImageData());
  }

  // A layer's transform moved (e.g. registration drag), dimensions unchanged.
  // Refresh extents/optimal zoom but don't touch the live view.
  else if (m_EventBucket->HasEvent(WrapperPhysicalExtentsChangeEvent()))
  {
    this->RefreshFullExtentRegion();
  }

  // TODO: what is the ValueChangeEvent here???
  else if (m_EventBucket->HasEvent(ViewportSizeReporter::ViewportResizeEvent()) ||
           m_EventBucket->HasEvent(DisplayLayoutModel::LayerLayoutChangeEvent()) ||
           m_EventBucket->HasEvent(ValueChangedEvent()))
  {
    // Recompute the viewport layout and dimensions
    this->UpdateViewportLayout();

    // We only react to the viewport resize if the zoom is not managed by the
    // coordinator. When zoom is managed, the coordinator will take care of
    // computing the optimal zoom and resetting the view
    if (this->IsSliceInitialized() && !m_ManagedZoom)
    {
      // Check if the zoom should be changed in response to this operation. This
      // is so if the zoom is currently equal to the optimal zoom for the current
      // fit target, and there is no linked zoom
      bool rezoom = m_ViewIsFit;

      // Just recompute the optimal zoom factor
      this->ComputeOptimalZoom();

      // Keep zoom optimal if before it was optimal
      if (rezoom)
      {
        this->SetViewZoom(m_OptimalViews[m_FitTarget].zoom);
        m_ViewIsFit = true;
      }
    }
  }

  if (m_EventBucket->HasEvent(ReferenceSpaceGeometryChangeEvent()) ||
      m_EventBucket->HasEvent(ViewportSizeReporter::ViewportResizeEvent()) ||
      m_EventBucket->HasEvent(DisplayLayoutModel::LayerLayoutChangeEvent()) ||
      m_EventBucket->HasEvent(ValueChangedEvent()) || m_EventBucket->HasEvent(CursorUpdateEvent()) ||
      m_EventBucket->HasEvent(SliceModelGeometryChangeEvent()) ||
      m_EventBucket->HasEvent(ChildPropertyChangedEvent(), m_ParentUI->GetGlobalDisplaySettings()))
  {
    // Viewport geometry pretty much   depends on everything!
    if (m_SliceInitialized && m_ViewZoom > 1.e-7)
    {
      this->UpdateUpstreamViewportGeometry();
      this->UpdateUpstreamThumbnailViewportGeometry();
      this->UpdateViewPositionInWorldSpace();
    }
  }
}

std::tuple<double, Vector2d> GenericSliceModel::ComputeOptimalZoomInternal(const itk::ImageRegion<3> &region)
{
  // Should be fully initialized
  assert(IsSliceInitialized());

  // Compute slice size in spatial coordinates
  Vector2d worldSize(region.GetSize()[0] * m_RefSpaceSpacing[0],
                     region.GetSize()[1] * m_RefSpaceSpacing[1]);

  // Set the view position (center of the region, scaled by spacing)
  Vector2d opt_pos =
    Vector2d((region.GetIndex()[0] + 0.5 * region.GetSize()[0]) * m_RefSpaceSpacing[0],
             (region.GetIndex()[1] + 0.5 * region.GetSize()[1]) * m_RefSpaceSpacing[1]);

  // Reduce the width and height of the slice by the margin
  Vector2ui szCanvas = this->GetCanvasSize();

  // Compute the ratios of window size to slice size
  Vector2d ratios(szCanvas(0) / worldSize(0), szCanvas(1) / worldSize(1));

  // The zoom factor is the bigger of these ratios, the number of pixels
  // on the screen per millimeter in world space
  return std::make_tuple(ratios.min_value(), opt_pos);
}

void GenericSliceModel::ComputeOptimalZoom()
{
  m_OptimalViews[FIT_SCENE].region = m_FullExtentRegion;
  m_OptimalViews[FIT_MAIN_IMAGE].region = m_MainImageRegion;
  m_OptimalViews[FIT_SEGMENTATION].region = m_ReferenceSpaceRegion;

  for (auto &ov : m_OptimalViews)
    std::tie(ov.zoom, ov.position) = ComputeOptimalZoomInternal(ov.region);
}

void GenericSliceModel::UpdateMainImageRegion()
{
  auto main_region_orig = m_ImageData->GetLayerRegionInReferenceSpace(m_ImageData->GetMain());
  m_MainImageRegion = m_ImageToDisplayTransform->TransformRegion(main_region_orig);
}

std::vector<ZoomFitTarget> GenericSliceModel::GetDistinctFitTargets() const
{
  std::vector<ZoomFitTarget> targets;
  for (int t = 0; t < FIT_TARGET_COUNT; t++)
  {
    bool distinct = true;
    for (auto u : targets)
      if (m_OptimalViews[t].SameInPlane(m_OptimalViews[u]))
        distinct = false;
    if (distinct)
      targets.push_back((ZoomFitTarget)t);
  }
  return targets;
}

ZoomFitTarget GenericSliceModel::GetNextFitTarget() const
{
  // The current target may duplicate an earlier one in this view; work with
  // the earlier one (the one that represents it in the cycle)
  auto targets = GetDistinctFitTargets();
  unsigned int k = 0;
  while (k < targets.size() && !m_OptimalViews[targets[k]].SameInPlane(m_OptimalViews[m_FitTarget]))
    k++;
  if (k == targets.size())
    return m_FitTarget;

  // Advance only if the view still shows the current fit; otherwise re-fit
  return m_ViewIsFit ? targets[(k + 1) % targets.size()] : targets[k];
}


GenericSliceModel
::~GenericSliceModel()
{
}

void
GenericSliceModel::UpdateViewPositionInWorldSpace()
{
  // Position of the current view center in slice coordinates
  Vector3d xVPSlice(
    m_ViewPosition[0] / m_RefSpaceSpacing[0], m_ViewPosition[1] / m_RefSpaceSpacing[1], 0);

  // Map to physical coordinates
  m_ViewPositionInWorldSpace = MapSliceToImagePhysical(xVPSlice);
}

void
GenericSliceModel::RestoreViewPositionInWorldSpace()
{
  Vector3d xVPSlice = MapImagePhysicalToSlice(m_ViewPositionInWorldSpace);
  m_ViewPosition[0] = xVPSlice[0] * m_RefSpaceSpacing[0];
  m_ViewPosition[1] = xVPSlice[1] * m_RefSpaceSpacing[1];
}

bool
GenericSliceModel::IsSliceInitialized() const
{
  return m_SliceInitialized && m_Driver && m_Driver->IsMainImageLoaded();
}

void
GenericSliceModel
::InitializeSlice(GenericImageData *imageData)
{
  // Store the image data pointer
  m_ImageData = imageData;

  // Quit if there is no image loaded
  if (!m_ImageData->IsMainLoaded())
    {
    m_SliceInitialized = false;
    return;
    }

  // Preserve a custom zoom across reinit (e.g. switching segmentations);
  // only snap to fit on first load or if already at the fit zoom level
  bool first_init = !m_SliceInitialized;
  bool rezoom = m_SliceInitialized && m_ViewIsFit;

  // Store the transforms between the display and image spaces
  m_ImageToDisplayTransform->SetTransform(
        imageData->GetImageGeometry()->GetImageToDisplayTransform(m_Id));
  m_DisplayToImageTransform->SetTransform(
    imageData->GetImageGeometry()->GetDisplayToImageTransform(m_Id));

  imageData->GetImageGeometry()->GetAnatomyToDisplayTransform(m_Id)->
      ComputeInverse(m_DisplayToAnatomyTransform);

  // Get the volume extents & voxel scale factors
  auto ref_region_orig = m_ImageData->GetReferenceSpaceImageRegion();
  auto full_region_orig = m_ImageData->GetFullExtentImageRegion();
  auto ref_spacing_orig = m_ImageData->GetReferenceSpaceSpacing();

  // Initialize quantities that depend on the image and its transform
  for(unsigned int i = 0; i < 3; i++)
    {
    // Get the direction in image space that corresponds to the i'th
    // direction in slice space
    m_ImageAxes[i] = m_DisplayToImageTransform->GetCoordinateIndexZeroBased(i);

    // Store the reference region in slice coordinates and the spacing in slice coordinates
    // m_RefSpaceRegion.SetIndex(i, ref_region_orig.GetIndex(m_ImageAxes[i]));
    // m_RefSpaceRegion.SetSize(i, ref_region_orig.GetSize(m_ImageAxes[i]));
    m_RefSpaceSpacing[i] = ref_spacing_orig[m_ImageAxes[i]];

    // Store full extent region in slice coordinates
    // m_FullExtentRegion.SetIndex(i, full_region_orig.GetIndex(m_ImageAxes[i]));
    // m_FullExtentRegion.SetSize(i, full_region_orig.GetSize(m_ImageAxes[i]));
    }

    // Compute the reference region and the full extent region in slice coordinates
    m_ReferenceSpaceRegion = m_ImageToDisplayTransform->TransformRegion(ref_region_orig);
    m_FullExtentRegion = m_ImageToDisplayTransform->TransformRegion(full_region_orig);
    UpdateMainImageRegion();

    // We have been initialized
    m_SliceInitialized = true;

    // Update the viewport dimensions
    UpdateViewportLayout();

    // Compute the optimal zoom for this slice
    ComputeOptimalZoom();

    // Snap to fit only on first load, or if the view wasn't customized
    if (first_init)
      m_FitTarget = FIT_SCENE;
    if (first_init || rezoom)
      m_ViewZoom = m_OptimalViews[m_FitTarget].zoom;

    // If the view was fit to its target, keep it fit (e.g. when an overlay
    // extends the scene); otherwise restore the view position to match the
    // previous world position
    if (rezoom)
      m_ViewPosition = m_OptimalViews[m_FitTarget].position;
    else if(!first_init)
      RestoreViewPositionInWorldSpace();
    m_ViewIsFit = first_init || rezoom;

    // Fire a modified event, forcing a repaint of the window
    InvokeEvent(ModelUpdateEvent());
}

void GenericSliceModel::RefreshFullExtentRegion()
{
  if (!IsSliceInitialized())
    return;

  // Recompute full extent, but leave m_ViewZoom/m_ViewPosition alone -
  // don't yank the view around during interactive registration
  auto full_region_orig = m_ImageData->GetFullExtentImageRegion();
  m_FullExtentRegion = m_ImageToDisplayTransform->TransformRegion(full_region_orig);
  UpdateMainImageRegion();
  ComputeOptimalZoom();
}

void
GenericSliceModel
::ResetViewToFit(ZoomFitTarget target)
{
  // Should be fully initialized
  assert(IsSliceInitialized());

  m_FitTarget = target;
  SetViewZoom(m_OptimalViews[target].zoom);
  SetViewPosition(m_OptimalViews[target].position);
  m_ViewIsFit = true;
}

Vector3d GenericSliceModel::MapSliceToImage(const Vector3d &xSlice)
{
  assert(IsSliceInitialized());

  // Get corresponding position in display space
  return m_DisplayToImageTransform->TransformPoint(xSlice);
}

Vector3d GenericSliceModel::MapSliceToImagePhysical(const Vector3d &xSlice)
{
  Vector3d xImage = this->MapSliceToImage(xSlice);
  auto *ref = this->GetDriver()->GetCurrentImageData()->GetReferenceSpaceWrapper();
  return ref->TransformVoxelCIndexToLPSCoordinates(xImage);
}

Vector3d GenericSliceModel::MapImagePhysicalToSlice(const Vector3d &xSlice)
{
  auto *ref = this->GetDriver()->GetCurrentImageData()->GetReferenceSpaceWrapper();
  Vector3d xImage = ref->TransformLPSCoordinatesToVoxelCIndex(xSlice);
  return this->MapImageToSlice(xImage);
}

/**
 * Map a point in image coordinates to slice coordinates
 */
Vector3d GenericSliceModel::MapImageToSlice(const Vector3d &xImage)
{
  assert(IsSliceInitialized());

  // Get corresponding position in display space
  return  m_ImageToDisplayTransform->TransformPoint(xImage);
}

Vector3d GenericSliceModel::MapMainImageToSlice(const Vector3d &xMain)
{
  // Map main image voxel coordinates to reference space voxel coordinates.
  // The continuous index has voxel centers at integers, hence the shift.
  itk::ContinuousIndex<double, 3> ci_main, ci_ref;
  for(unsigned int i = 0; i < 3; i++)
    ci_main[i] = xMain[i] - 0.5;
  m_Driver->GetCurrentImageData()->GetMain()->TransformWrappedImageCIndexToReferenceCIndex(ci_main, ci_ref);

  Vector3d xRef;
  for(unsigned int i = 0; i < 3; i++)
    xRef[i] = ci_ref[i] + 0.5;
  return this->MapImageToSlice(xRef);
}

Vector3d GenericSliceModel::MapSliceToMainImage(const Vector3d &xSlice)
{
  Vector3d xRef = this->MapSliceToImage(xSlice);
  itk::ContinuousIndex<double, 3> ci_main, ci_ref;
  for(unsigned int i = 0; i < 3; i++)
    ci_ref[i] = xRef[i] - 0.5;
  m_Driver->GetCurrentImageData()->GetMain()->TransformReferenceCIndexToWrappedImageCIndex(ci_ref, ci_main);

  Vector3d xMain;
  for(unsigned int i = 0; i < 3; i++)
    xMain[i] = ci_main[i] + 0.5;
  return xMain;
}

Vector2d GenericSliceModel::MapSliceToWindow(const Vector3d &xSlice)
{
  assert(IsSliceInitialized());

  // Adjust the slice coordinates by the scaling amounts
  Vector2d uvScaled(
    xSlice(0) * m_RefSpaceSpacing(0), xSlice(1) * m_RefSpaceSpacing(1));

  // Compute the window coordinates
  Vector2ui size = this->GetCanvasSize();
  Vector2d uvWindow =
    m_ViewZoom * (uvScaled - m_ViewPosition) +
      Vector2d(0.5 * size[0], 0.5 * size[1]);

  // That's it, the projection matrix is set up in the scaled-slice coordinates
  return uvWindow;
}

std::pair<Vector2d, Vector2d>
GenericSliceModel::GetSliceCornersInWindowCoordinates() const
{
  std::pair<Vector2d, Vector2d> corners;

  Vector2d uv0(0, 0);
  Vector2d uv1(m_ReferenceSpaceRegion.GetIndex(0) * m_RefSpaceSpacing[0],
               m_ReferenceSpaceRegion.GetIndex(1) * m_RefSpaceSpacing[1]);

  Vector2ui size = this->GetCanvasSize();
  Vector2d ctr(0.5 * size[0], 0.5 * size[1]);
  corners.first = m_ViewZoom * (uv0 - m_ViewPosition) + ctr;
  corners.second = m_ViewZoom * (uv1 - m_ViewPosition) + ctr;
  return corners;
}

Vector3d GenericSliceModel::MapWindowToSlice(const Vector2d &uvWindow)
{
  assert(IsSliceInitialized() && m_ViewZoom > 0);

  // Compute the scaled slice coordinates
  Vector2ui size = this->GetCanvasSize();
  Vector2d winCenter(0.5 * size[0],0.5 * size[1]);
  Vector2d uvScaled =
    m_ViewPosition + (uvWindow - winCenter) / m_ViewZoom;

  // The window coordinates are already in the scaled-slice units
  Vector3d uvSlice(
    uvScaled(0) / m_RefSpaceSpacing(0),
    uvScaled(1) / m_RefSpaceSpacing(1),
    this->GetCursorPositionInSliceCoordinates()[2]);

  // Return this vector
  return uvSlice;
}

Vector3d GenericSliceModel::MapWindowOffsetToSliceOffset(const Vector2d &uvWindowOffset)
{
  assert(IsSliceInitialized() && m_ViewZoom > 0);

  Vector2d uvScaled = uvWindowOffset / m_ViewZoom;

  // The window coordinates are already in the scaled-slice units
  Vector3d uvSlice(
    uvScaled(0) / m_RefSpaceSpacing(0),
    uvScaled(1) / m_RefSpaceSpacing(1),
    0);

  // Return this vector
  return uvSlice;
}

Vector2d GenericSliceModel::MapSliceToPhysicalWindow(const Vector3d &xSlice)
{
  assert(IsSliceInitialized());

  // Compute the physical window coordinates
  Vector2d uvPhysical;
  uvPhysical[0] = xSlice[0] * m_RefSpaceSpacing[0];
  uvPhysical[1] = xSlice[1] * m_RefSpaceSpacing[1];

  return uvPhysical;
}

Vector3d GenericSliceModel::MapPhysicalWindowToSlice(const Vector2d &uvPhysical)
{
  assert(IsSliceInitialized());

  Vector3d xSlice;
  xSlice[0] = uvPhysical[0] / m_RefSpaceSpacing[0];
  xSlice[1] = uvPhysical[1] / m_RefSpaceSpacing[1];
  xSlice[2] = this->GetCursorPositionInSliceCoordinates()[2];

  return xSlice;
}

void
GenericSliceModel
::SetViewPositionRelativeToCursor(Vector2d offset)
{
  // Get the crosshair position
  Vector3i xCursorInteger = m_Driver->GetCursorPosition();

  // Shift the cursor position by by 0.5 in order to have it appear
  // between voxels
  Vector3d xCursorImage = to_double(xCursorInteger) + Vector3d(0.5);

  // Get the cursor position on the slice
  Vector3d xCursorSlice = MapImageToSlice(xCursorImage);

  // Subtract from the view position
  Vector2d vp;
  vp[0] = offset[0] + xCursorSlice[0] * m_RefSpaceSpacing[0];
  vp[1] = offset[1] + xCursorSlice[1] * m_RefSpaceSpacing[1];
  SetViewPosition(vp);
}

Vector2d GenericSliceModel::GetViewPositionRelativeToCursor()
{
  // Get the crosshair position
  Vector3i xCursorInteger = m_Driver->GetCursorPosition();

  // Shift the cursor position by by 0.5 in order to have it appear
  // between voxels
  Vector3d xCursorImage = to_double(xCursorInteger) + Vector3d(0.5);

  // Get the cursor position on the slice
  Vector3d xCursorSlice = MapImageToSlice(xCursorImage);

  // Subtract from the view position
  Vector2d offset;
  offset[0] = m_ViewPosition[0] - xCursorSlice[0] * m_RefSpaceSpacing[0];
  offset[1] = m_ViewPosition[1] - xCursorSlice[1] * m_RefSpaceSpacing[1];

  return offset;
}

void GenericSliceModel::CenterViewOnCursor()
{
  Vector2d offset; offset.fill(0.0);
  this->SetViewPositionRelativeToCursor(offset);
}

void GenericSliceModel::SetViewZoom(double zoom)
{
  assert(zoom > 0);
  if (zoom != m_ViewZoom)
    m_ViewIsFit = false;
  m_ViewZoom = zoom;
  this->Modified();
  this->InvokeEvent(SliceModelGeometryChangeEvent());
}

void GenericSliceModel::SetViewZoomInLogicalPixels(double zoom)
{
  this->SetViewZoom(zoom * m_SizeReporter->GetViewportPixelRatio());
}

void GenericSliceModel::SetViewZoomInLogicalPixelsKeepingCursor(double zoom)
{
  double newzoom = zoom * m_SizeReporter->GetViewportPixelRatio();
  if(newzoom == m_ViewZoom)
    return;

  // Find where the cursor is on the screen (the crosshairs are drawn in the
  // middle of the voxel). If it's in view, the view position is changed so
  // that the cursor stays in the same place after zooming
  Vector3d xCursor = MapImageToSlice(to_double(m_Driver->GetCursorPosition()) + Vector3d(0.5));
  Vector2d uvCursor = MapSliceToWindow(xCursor);
  Vector2ui size = this->GetCanvasSize();
  if(uvCursor[0] >= 0 && uvCursor[0] <= size[0] && uvCursor[1] >= 0 && uvCursor[1] <= size[1])
    {
    Vector2d p(xCursor[0] * m_RefSpaceSpacing[0], xCursor[1] * m_RefSpaceSpacing[1]);
    SetViewPosition(p - (p - m_ViewPosition) * (m_ViewZoom / newzoom));
    }

  SetViewZoom(newzoom);
}

void GenericSliceModel::PanViewByFraction(const Vector2d &fraction)
{
  // The view position is in millimeters, so the offset on the screen is
  // divided by the zoom
  Vector2ui size = this->GetCanvasSize();
  Vector2d offset(fraction[0] * size[0], fraction[1] * size[1]);
  SetViewPosition(m_ViewPosition + offset / m_ViewZoom);
}

double GenericSliceModel::GetViewZoomInLogicalPixels() const
{
  double zoom_physical = this->GetViewZoom();
  return zoom_physical / m_SizeReporter->GetViewportPixelRatio();
}

/*
GenericSliceModel *
GenericSliceModel
::GenericSliceModel()
{
  SliceWindowCoordinator *swc = m_ParentUI->GetSliceCoordinator();
  return swc->GetWindow( (m_Id+1) % 3);
}
*/

bool
GenericSliceModel
::IsThumbnailOn()
{
  const GlobalDisplaySettings *gds = m_ParentUI->GetGlobalDisplaySettings();
  return gds->GetFlagDisplayZoomThumbnail() && (m_ViewZoom > GetOptimalZoom());
}

const SliceViewportLayout::SubViewport *GenericSliceModel::GetHoveredViewport()
{
  for(int i = 0; i < m_ViewportLayout.vpList.size(); i++)
    {
    const SliceViewportLayout::SubViewport *vpcand = &m_ViewportLayout.vpList[i];
    if(vpcand->layer_id == this->GetHoveredImageLayerId()
       && (vpcand->isThumbnail == this->GetHoveredImageIsThumbnail()))
      return vpcand;
    }

  return NULL;
}

Vector3d GenericSliceModel::GetCursorPositionInSliceCoordinates()
{
  Vector3i cursorImageSpace = m_Driver->GetCursorPosition();
  Vector3d cursorDisplaySpace =
    m_ImageToDisplayTransform->TransformPoint(
      to_double(cursorImageSpace) + Vector3d(0.5));
  return cursorDisplaySpace;
}

int GenericSliceModel::GetSliceIndex()
{
  Vector3i cursorImageSpace = m_Driver->GetCursorPosition();
  return cursorImageSpace[m_ImageAxes[2]];
}


void GenericSliceModel::UpdateSliceIndex(int newIndex)
{
  Vector3i cursorImageSpace = m_Driver->GetCursorPosition();
  cursorImageSpace[m_ImageAxes[2]] = newIndex;
  m_Driver->SetCursorPosition(cursorImageSpace);
}

void GenericSliceModel::ComputeThumbnailProperties()
{
  // Get the global display settings
  const GlobalDisplaySettings *gds = m_ParentUI->GetGlobalDisplaySettings();

  // The thumbnail will occupy a specified fraction of the target canvas
  double xFraction = 0.01 * gds->GetZoomThumbnailSizeInPercent();

  // But it must not exceed a predefined size in pixels in either dimension
  double xThumbMax = gds->GetZoomThumbnailMaximumSize();

  // Recompute the fraction based on maximum size restriction
  Vector2ui size = this->GetCanvasSize();
  double xNewFraction = xFraction;
  if( size[0] * xNewFraction > xThumbMax )
    xNewFraction = xThumbMax * 1.0 / size[0];
  if( size[1] * xNewFraction > xThumbMax )
    xNewFraction = xThumbMax * 1.0 / size[1];

  // Set the position and size of the thumbnail, in pixels
  m_ThumbnailZoom = xNewFraction * GetOptimalZoom();
  m_ZoomThumbnailPosition.fill(5);
  m_ZoomThumbnailSize[0] =
    std::max(1, (int)(m_ReferenceSpaceRegion.GetSize(0) * m_RefSpaceSpacing[0] * m_ThumbnailZoom));
  m_ZoomThumbnailSize[1] =
    std::max(1, (int)(m_ReferenceSpaceRegion.GetSize(1) * m_RefSpaceSpacing[1] * m_ThumbnailZoom));
}

unsigned int GenericSliceModel::GetNumberOfSlices() const
{
  return m_ReferenceSpaceRegion.GetSize(2);
}

/*
void GenericSliceModel::OnSourceDataUpdate()
{
  this->InitializeSlice(m_Driver->GetCurrentImageData());
}
*/

void
GenericSliceModel::SetViewPosition(Vector2d pos)
{
  if (m_ViewPosition != pos)
  {
    // Set view position in slice*spacing coordinates (fragile, depends on ref space)
    m_ViewPosition = pos;
    m_ViewIsFit = false;

    // Update the view position in world space (more robust)
    UpdateViewPositionInWorldSpace();

    // Fire event
    InvokeEvent(SliceModelGeometryChangeEvent());
  }
}

Vector3d
GenericSliceModel::GetReferenceSpaceSpacing() const
{
  return m_RefSpaceSpacing;
}

Vector3i
GenericSliceModel::GetReferenceSpaceSize() const
{
  return Vector3i(m_ReferenceSpaceRegion.GetSize());
}

bool
GenericSliceModel::IsSliceInReferenceSpace(const Vector3i &xImage)
{
  // A position is on a valid slice iff clamping it to the reference space
  // does not move it along the slice-normal axis (reuses the same clamp()
  // call already trusted for in-plane bounds, instead of a separate
  // hand-rolled range check).
  auto seg_region = m_Driver->GetCurrentImageData()->GetReferenceSpaceImageRegion();
  auto clamped = xImage.clamp(seg_region.GetIndex(), seg_region.GetUpperIndex());
  int  axis = (int) this->GetSliceDirectionInImageSpace();
  return clamped[axis] == xImage[axis];
}

std::pair<Vector2d, Vector2d> GenericSliceModel::GetReferenceSpaceCorners() const
{
  Vector2d c0(0.0, 0.0);
  Vector2d c1(m_ReferenceSpaceRegion.GetSize(0) * m_RefSpaceSpacing[0],
              m_ReferenceSpaceRegion.GetSize(1) * m_RefSpaceSpacing[1]);
  return std::make_pair(c0, c1);
}

/*
GenericSliceWindow::EventHandler
::EventHandler(GenericSliceWindow *parent)
: InteractionMode(parent->GetCanvas())
{
  m_Parent = parent;
}

void
GenericSliceWindow::EventHandler
::Register()
{
  m_Driver = m_Parent->m_Driver;
  m_ParentUI = m_Parent->m_ParentUI;
  m_GlobalState = m_Parent->m_GlobalState;
}

#include <itksys/SystemTools.hxx>

int
GenericSliceWindow::OnDragAndDrop(const FLTKEvent &event)
{
  // Check if it is a real file
  if(event.Id == FL_PASTE)
    {
    if(itksys::SystemTools::FileExists(Fl::event_text(), true))
      {
      m_ParentUI->OpenDraggedContent(Fl::event_text(), true);
      return 1;
      }
    return 0;
    }
  else
    return 1;
}
*/


unsigned int
GenericSliceModel
::MergeSliceSegmentation(itk::Image<unsigned char, 2> *drawing)
{
  // Z position of slice
  double zpos = this->GetCursorPositionInSliceCoordinates()[2];
  return m_Driver->UpdateSegmentationWithSliceDrawing(
        drawing, m_DisplayToImageTransform, zpos, true,"Polygon Drawing");
}

Vector2ui GenericSliceModel::GetSize()
{
  Vector2ui viewport = m_SizeReporter->GetViewportSize();
  DisplayLayoutModel *dlm = m_ParentUI->GetDisplayLayoutModel();
  Vector2ui layout = dlm->GetSliceViewLayerTilingModel()->GetValue();
  unsigned int rows = layout[0], cols = layout[1];
  return Vector2ui(viewport[0] / cols, viewport[1] / rows);
}

Vector2ui GenericSliceModel::GetSizeInLogicalPixels()
{
  Vector2ui size = this->GetSize();
  size[0] = (unsigned int) (size[0] / m_SizeReporter->GetViewportPixelRatio());
  size[1] = (unsigned int) (size[1] / m_SizeReporter->GetViewportPixelRatio());
  return size;
}

Vector2ui GenericSliceModel::GetCanvasSize() const
{
  assert(m_ViewportLayout.vpList.size() > 0);
  assert(!m_ViewportLayout.vpList.front().isThumbnail);
  return m_ViewportLayout.vpList.front().size;
}

bool GenericSliceModel::IsTiling() const
{
  return m_Driver->GetGlobalState()->GetSliceViewLayerLayout() == LAYOUT_TILED;
}

void GenericSliceModel::GetNonThumbnailViewport(Vector2ui &pos, Vector2ui &size)
{
  // Initialize to the entire view
  pos.fill(0);
  size = m_SizeReporter->GetViewportSize();

  DisplayLayoutModel *dlm = this->GetParentUI()->GetDisplayLayoutModel();
  LayerLayout tiling = dlm->GetSliceViewLayerLayoutModel()->GetValue();

  // Are thumbnails being used?
  // TODO: this should be done through a state variable
  if(tiling == LAYOUT_STACKED && dlm->GetNumberOfGroundLevelLayersModel()->GetValue() > 1)
    {
    for(int i = 0; i < m_ViewportLayout.vpList.size(); i++)
      {
      const SliceViewportLayout::SubViewport &sv = m_ViewportLayout.vpList[i];
      if(!sv.isThumbnail)
        {
        pos = sv.pos;
        size = sv.size;
        break;
        }
      }
    }
}


ImageWrapperBase *GenericSliceModel::GetThumbnailedLayerAtPosition(int x, int y)
{
  bool isThumb;
  ImageWrapperBase *layer = this->GetContextLayerAtPosition(x, y, isThumb);
  return isThumb ? layer : NULL;
}

ImageWrapperBase *GenericSliceModel::GetContextLayerAtPosition(int x, int y, bool &outIsThumbnail)
{
  x *= m_SizeReporter->GetViewportPixelRatio();
  y *= m_SizeReporter->GetViewportPixelRatio();
  for(int i = 0; i < m_ViewportLayout.vpList.size(); i++)
    {
    const SliceViewportLayout::SubViewport &sv = m_ViewportLayout.vpList[i];
    if(x >= sv.pos[0] && y >= sv.pos[1]
       && x < sv.pos[0] + sv.size[0] && y < sv.pos[1] + sv.size[1])
      {
      outIsThumbnail = sv.isThumbnail;
      return m_Driver->GetCurrentImageData()->FindLayer(sv.layer_id, false);
      }
    }
  return NULL;
}


bool GenericSliceModel
::GetSliceIndexValueAndDomain(int &value, NumericValueRange<int> *domain)
{
  if(!m_Driver->IsMainImageLoaded())
    return false;

  value = this->GetSliceIndex();
  if(domain)
    {
    // The slice index is a reference space voxel index, so its range is
    // taken from the full extent region in reference space voxels. The
    // display space region m_FullExtentRegion cannot be used here, because
    // it is flipped along the slice axis in some views.
    auto fe_region = m_ImageData->GetFullExtentImageRegion();
    int axis = m_ImageAxes[2];
    int lo = fe_region.GetIndex(axis);
    domain->Set(lo, lo + (int) fe_region.GetSize(axis) - 1, 1);
    }
  return true;
}

void GenericSliceModel::SetSlideIndexValue(int value)
{
  this->UpdateSliceIndex(value);
}

bool
GenericSliceModel
::GetCurrentComponentInSelectedLayerValueAndDomain(
    unsigned int &value, NumericValueRange<unsigned int> *domain)
{
  // Make sure there is a layer selected and it's a multi-component layer
  if(!m_Driver->IsMainImageLoaded())
    return false;

  ImageWrapperBase *layer =
      m_Driver->GetCurrentImageData()->FindLayer(
        m_Driver->GetGlobalState()->GetSelectedLayerId(), false);

  if(!layer || layer->GetNumberOfComponents() <= 1)
    return false;

  // Make sure the display mode is to scroll through components
  AbstractMultiChannelDisplayMappingPolicy *dpolicy =
      static_cast<AbstractMultiChannelDisplayMappingPolicy *>(layer->GetDisplayMapping());

  // Get the current display mode
  MultiChannelDisplayMode mode = dpolicy->GetDisplayMode();

  // Mode must be single component
  if(!mode.IsSingleComponent())
    return false;

  // Finally we can return a value and range
  value = mode.SelectedComponent;
  if(domain)
    domain->Set(0, layer->GetNumberOfComponents()-1, 1);

  return true;
}

void GenericSliceModel::SetCurrentComponentInSelectedLayerValue(unsigned int value)
{
  // Get the target layer
  ImageWrapperBase *layer =
      m_Driver->GetCurrentImageData()->FindLayer(
        m_Driver->GetGlobalState()->GetSelectedLayerId(), false);

  assert(layer);

  // Get the target policy
  AbstractMultiChannelDisplayMappingPolicy *dpolicy =
      static_cast<AbstractMultiChannelDisplayMappingPolicy *>(layer->GetDisplayMapping());
  MultiChannelDisplayMode mode = dpolicy->GetDisplayMode();

  assert(mode.IsSingleComponent());

  // Update the mode
  mode.SelectedComponent = value;
  dpolicy->SetDisplayMode(mode);
  }

bool GenericSliceModel::GetSliceIndexTextValue(std::string &value)
{
  if(!m_Driver->IsMainImageLoaded())
    return false;

  // The slice number and number of slices are relative to the reference
  // space (active segmentation). When the scene extends beyond it, the slice
  // number can be outside of 1..n (e.g., "-19 of 50").
  int pos = this->GetSliceIndex(), n = this->GetNumberOfSlices();
  std::ostringstream oss;
  oss << (pos + 1) << " of " << n;
  value = oss.str();
  return true;
}

void GenericSliceModel::UpdateViewportLayout()
{
  // Get the information about how the viewport is split into sub-viewports
  DisplayLayoutModel *dlm = this->GetParentUI()->GetDisplayLayoutModel();
  Vector2ui layout = dlm->GetSliceViewLayerTilingModel()->GetValue();
  int nrows = (int) layout[0];
  int ncols = (int) layout[1];

  // Number of ground-level layers - together with the tiling, this determines
  // the behavior of the display
  int n_base_layers = dlm->GetNumberOfGroundLevelLayersModel()->GetValue();

  // Get the dimensions of the main viewport (in real pixels, not logical pixels)
  unsigned int w = m_SizeReporter->GetViewportSize()[0];
  unsigned int h = m_SizeReporter->GetViewportSize()[1];

  // Get the current image data
  GenericImageData *id = this->GetDriver()->GetCurrentImageData();

  // Clear the viewport array
  m_ViewportLayout.vpList.clear();

  // Is there anything to do?
  if(!this->GetDriver()->IsMainImageLoaded())
    return;

  // Is tiling being used
  if(nrows == 1 && ncols == 1)
    {
    // There is no tiling. One base layer is emphasized
    if(n_base_layers == 1)
      {
      // There is only one base layer (main). It's viewport occupies the whole screen
      SliceViewportLayout::SubViewport vp;
      vp.pos = Vector2ui(0, 0);
      vp.size = Vector2ui(w, h);
      vp.isThumbnail = false;
      vp.layer_id = id->GetMain()->GetUniqueId();
      m_ViewportLayout.vpList.push_back(vp);
      }
    else
      {
      // We are in thumbnail mode. Draw the selected layer big and all the ground-level
      // layers small, as thumbnails.
      unsigned int margin = 4;

      // The preferred width of the thumbnails (without margin)
      int k = n_base_layers;

      // This is a complicated calculation to make sure it all fits
      double max_thumb_size = dlm->GetThumbnailRelativeSize() / 100.0;
      double thumb_wd =
          std::min(max_thumb_size * w - 2 * margin,
                   (h - (1.0 + k) * margin) * (w - 2.0 * margin) / ((h - margin) * (1.0 + k)));

      double thumb_hd = h * thumb_wd / (w - thumb_wd - 2.0 * margin);

      // Round down the thumb sizes
      unsigned int thumb_w = (unsigned int) thumb_wd;
      unsigned int thumb_h = (unsigned int) thumb_hd;

      // Set the bottom of the first thumbnail
      unsigned int thumb_y = h - thumb_h - margin + 1;

      // Go through eligible layers
      for(LayerIterator it = id->GetLayers(); !it.IsAtEnd(); ++it)
        {
        if(it.GetRole() == MAIN_ROLE || !it.GetLayer()->IsSticky())
          {
          // Is this the visible layer?
          if(this->GetDriver()->GetGlobalState()->GetSelectedLayerId()
             == it.GetLayer()->GetUniqueId())
            {
            SliceViewportLayout::SubViewport vp;
            vp.layer_id = it.GetLayer()->GetUniqueId();
            vp.pos = Vector2ui(0, 0);
            vp.size = Vector2ui(w - thumb_w - 2 * margin, h);
            vp.isThumbnail = false;

            // Notice we are sticking this viewport in the beginning! It's primary.
            m_ViewportLayout.vpList.insert(m_ViewportLayout.vpList.begin(), vp);
            }

          // Either way, add the layer to the thumbnail region
          SliceViewportLayout::SubViewport vp;
          vp.layer_id = it.GetLayer()->GetUniqueId();
          vp.pos = Vector2ui(w - thumb_w - margin, thumb_y);
          vp.size = Vector2ui(thumb_w, thumb_h);
          vp.isThumbnail = true;
          m_ViewportLayout.vpList.push_back(vp);

          thumb_y -= thumb_h + margin;
          }
        }
      }
    }
  else
    {
    double cell_w = w / ncols;
    double cell_h = h / nrows;
    for(int irow = 0; irow < nrows; irow++)
      for(int icol = 0; icol < ncols; icol++)
        if(m_ViewportLayout.vpList.size() < n_base_layers)
          {
          SliceViewportLayout::SubViewport vp;
          vp.pos = Vector2ui(icol * cell_w, (nrows - 1 - irow) * cell_h);
          vp.size = Vector2ui(cell_w, cell_h);
          vp.isThumbnail = false;
          vp.layer_id = this->GetLayerForNthTile(irow, icol)->GetUniqueId();
          m_ViewportLayout.vpList.push_back(vp);
          }
    }
}

void GenericSliceModel::UpdateUpstreamViewportGeometry()
{
  // In this function, we have to figure out where the active viewport
  // is located in the physical image space of ITK-SNAP.
  GenericImageData *gid = this->GetImageData();

  // Get the display image spec corresponding to the current viewport
  GenericImageData::ImageBaseType *dispimg =
    gid->GetDisplayViewportGeometry(DisplaySliceIndex(this->GetId(), DISPLAY_SLICE_MAIN));

  // Get the primary viewport - this is what affects everything else
  SliceViewportLayout::SubViewport &vp = m_ViewportLayout.vpList.front();

  // The size of the viewport is fairly easy
  GenericImageData::RegionType region;
  region.SetSize(0, vp.size[0]); region.SetSize(1, vp.size[1]); region.SetSize(2, 1);

  // The spacing of the viewport in physical units. This refers to the size of each
  // pixel. The easiest way to determine this is to map the edges of the viewport to
  // physical image coordinates
  Vector2d u[3];
  Vector3d s[4];
  Vector3d x[4];

  // Define the corners of the viewport in screen pixel units
  u[0][0] = 0;
  u[0][1] = 0;
  u[1][0] = u[0][0] + vp.size[0]; u[1][1] = u[0][1];
  u[2][0] = u[0][0]; u[2][1] = u[0][1] + vp.size[1];

  // Map into slice coordinates, adding the third dimension
  s[0] = this->MapWindowToSlice(u[0]);
  s[1] = this->MapWindowToSlice(u[1]);
  s[2] = this->MapWindowToSlice(u[2]);
  s[3] = this->MapWindowToSlice(u[0]);
  s[3][2] += m_DisplayToImageTransform->GetCoordinateOrientation(2);

  // Map these four points into the physical image space
  for(int i = 0; i < 4; i++)
    {
    // Shift by half-voxel in the in-plane dimensions
    s[i][0] -= this->GetDisplayToImageTransform()->GetCoordinateOrientation(0) * 0.5;
    s[i][1] -= this->GetDisplayToImageTransform()->GetCoordinateOrientation(1) * 0.5;

    itk::ContinuousIndex<double, 3> j = to_itkContinuousIndex(this->MapSliceToImage(s[i]));
    itk::Point<double, 3> px;
    gid->GetReferenceSpace()->TransformContinuousIndexToPhysicalPoint(j, px);
    x[i] = Vector3d(px);
    }

  // Spacing - divide the length of each edge by the size in voxels
  GenericImageData::ImageBaseType::SpacingType spacing;
  spacing[0] = (x[1] - x[0]).magnitude() / vp.size[0];
  spacing[1] = (x[2] - x[0]).magnitude() / vp.size[1];
  spacing[2] = (x[3] - x[0]).magnitude();

  // Origin - the coordinates of the first point, plus a half-voxel
  Vector3d origin = x[0];
  origin += (x[1] - x[0]) / (2.0 * vp.size[0]);
  origin += (x[2] - x[0]) / (2.0 * vp.size[1]);
  origin -= (x[3] - x[0]) / 2.0;

  // Direction cosines - these are the normalized directions
  GenericImageData::ImageBaseType::DirectionType dir;
  for(int col = 0; col < 3; col++)
    {
    Vector3d dirvec = (x[col+1] - x[0]).normalize();
    for(int row = 0; row < 3; row++)
      dir(row, col) = dirvec[row];
    }

  // Set all of the parameters for the reference image
  dispimg->SetSpacing(spacing);
  dispimg->SetOrigin(to_itkPoint(origin));
  dispimg->SetDirection(dir);
  dispimg->SetRegions(region);
}

void
GenericSliceModel::UpdateUpstreamThumbnailViewportGeometry()
{
  // In this function, we have to figure out where the active viewport
  // is located in the physical image space of ITK-SNAP.
  GenericImageData *gid = this->GetImageData();

  // Get the display image spec corresponding to the current viewport
  GenericImageData::ImageBaseType *dispimg =
    gid->GetDisplayViewportGeometry(DisplaySliceIndex(this->GetId(), DISPLAY_SLICE_THUMBNAIL));

  // Get the viewport for the zoom thumbnail
  this->ComputeThumbnailProperties();

  // The size of the viewport matches the size of the zoom thumbnail
  GenericImageData::RegionType region;
  region.SetSize(0, m_ZoomThumbnailSize[0]);
  region.SetSize(1, m_ZoomThumbnailSize[1]);
  region.SetSize(2, 1);

  // Define the corners of the zoom thumbnail

  // The spacing of the viewport in physical units. This refers to the size of each
  // pixel. The easiest way to determine this is to map the edges of the viewport to
  // physical image coordinates
  Vector3d s[4];
  Vector3d x[4];

  // Map into slice coordinates, adding the third dimension
  double z0 = this->GetCursorPositionInSliceCoordinates()[2];
  double z1 = z0 + m_DisplayToImageTransform->GetCoordinateOrientation(2);
  s[0] = Vector3d(0, 0, z0);
  s[1] = Vector3d(this->GetReferenceSpaceSize()[0], 0, z0);
  s[2] = Vector3d(0, this->GetReferenceSpaceSize()[1], z0);
  s[3] = Vector3d(0, 0, z1);

  // Map these four points into the physical image space
  for (int i = 0; i < 4; i++)
  {
    // Shift by half-voxel in the in-plane dimensions
    s[i][0] -= this->GetDisplayToImageTransform()->GetCoordinateOrientation(0) * 0.5;
    s[i][1] -= this->GetDisplayToImageTransform()->GetCoordinateOrientation(1) * 0.5;

    itk::ContinuousIndex<double, 3> j = to_itkContinuousIndex(this->MapSliceToImage(s[i]));
    itk::Point<double, 3>           px;
    gid->GetReferenceSpace()->TransformContinuousIndexToPhysicalPoint(j, px);
    x[i] = Vector3d(px);
  }

  // Spacing - divide the length of each edge by the size in voxels
  GenericImageData::ImageBaseType::SpacingType spacing;
  spacing[0] = (x[1] - x[0]).magnitude() / m_ZoomThumbnailSize[0];
  spacing[1] = (x[2] - x[0]).magnitude() / m_ZoomThumbnailSize[1];
  spacing[2] = (x[3] - x[0]).magnitude();

  // Origin - the coordinates of the first point, plus a half-voxel
  Vector3d origin = x[0];

  // TODO: check this calculation
  origin += (x[1] - x[0]) / (2.0 * m_ZoomThumbnailSize[0]);
  origin += (x[2] - x[0]) / (2.0 * m_ZoomThumbnailSize[1]);
  origin -= (x[3] - x[0]) / 2.0;

  // Direction cosines - these are the normalized directions
  GenericImageData::ImageBaseType::DirectionType dir;
  for (int col = 0; col < 3; col++)
  {
    Vector3d dirvec = (x[col + 1] - x[0]).normalize();
    for (int row = 0; row < 3; row++)
      dir(row, col) = dirvec[row];
  }

  // Set all of the parameters for the reference image
  dispimg->SetSpacing(spacing);
  dispimg->SetOrigin(to_itkPoint(origin));
  dispimg->SetDirection(dir);
  dispimg->SetRegions(region);
}

ImageWrapperBase *GenericSliceModel::GetLayerForNthTile(int row, int col)
{
  // Number of divisions
  DisplayLayoutModel *dlm = this->GetParentUI()->GetDisplayLayoutModel();
  Vector2ui layout = dlm->GetSliceViewLayerTilingModel()->GetValue();
  int nrows = (int) layout[0], ncols = (int) layout[1];

  // This code is used if the layout is actually tiled
  if(ncols > 1 || nrows > 1)
    {
    // How many layers to go until we get to the one we want to paint?
    int togo = row * ncols + col;

    // Skip all layers until we get to the sticky layer we want to paint
    for(LayerIterator it(this->GetImageData()); !it.IsAtEnd(); ++it)
      {
      if(it.GetRole() == MAIN_ROLE || !it.GetLayer()->IsSticky())
        {
        if(togo == 0)
          return it.GetLayer();
        togo--;
        }
      }
    }
  else
    {
    for(LayerIterator it(this->GetImageData()); !it.IsAtEnd(); ++it)
      {
      if(it.GetLayer() && it.GetLayer()->GetUniqueId() ==
         this->GetDriver()->GetGlobalState()->GetSelectedLayerId())
        {
        return it.GetLayer();
        }
      }
    }

  return NULL;
}

Vector3d GenericSliceModel::ComputeGridPosition(
    const Vector3d &disp_pix,
    const itk::Index<2> &slice_index,
    ImageWrapperBase *vecimg)
{

  // The pixel must be mapped to native
  Vector3d disp;
  disp[0] = vecimg->GetNativeIntensityMapping()->MapInternalToNative(disp_pix[0]);
  disp[1] = vecimg->GetNativeIntensityMapping()->MapInternalToNative(disp_pix[1]);
  disp[2] = vecimg->GetNativeIntensityMapping()->MapInternalToNative(disp_pix[2]);

  // This is the physical coordinate of the current pixel - in LPS
  Vector3d xPhys;
  if(vecimg->IsSlicingOrthogonal())
    {
    // The pixel gives the displacement in LPS coordinates (by ANTS/Greedy convention)
    // We need to map it back into the slice domain. First, we need to know the 3D index
    // of the current pixel in the image space
    Vector3d xSlice;
    xSlice[0] = slice_index[0] + 0.5;
    xSlice[1] = slice_index[1] + 0.5;
    xSlice[2] = this->GetCursorPositionInSliceCoordinates()[2];

    // For orthogonal slicing, the input coordinates are in units of image voxels
    xPhys = this->MapSliceToImagePhysical(xSlice);

    // Add displacement and map back to slice space
    itk::ContinuousIndex<double, 3> cix;
    itk::Point<double, 3> pt = to_itkPoint(xPhys + disp);

    this->GetDriver()->GetCurrentImageData()->GetReferenceSpace()
        ->TransformPhysicalPointToContinuousIndex(pt, cix);

    // The displaced location in slice coordinates
    Vector3d disp_slice = this->MapImageToSlice(Vector3d(cix));

    return disp_slice;
    }
  else
    {
    // Otherwise, the slice coordinates are relative to the rendered slice
    GenericImageData *gid = this->GetImageData();
    GenericImageData::ImageBaseType *dispimg =
      gid->GetDisplayViewportGeometry(DisplaySliceIndex(this->GetId(), DISPLAY_SLICE_MAIN));

    // Use that image to transform coordinates
    itk::Point<double, 3> pPhys;
    itk::Index<3> index;
    index[0] = slice_index[0]; index[1] = slice_index[1]; index[2] = 0;
    dispimg->TransformIndexToPhysicalPoint(index, pPhys);
    xPhys = pPhys;

    // Map this physical position to slice coordinate system
    itk::Point<double, 3> pt = to_itkPoint(xPhys + disp);
    itk::ContinuousIndex<double, 3> cix;
    this->GetDriver()->GetCurrentImageData()->GetReferenceSpace()
        ->TransformPhysicalPointToContinuousIndex(pt, cix);
    return this->MapImageToSlice(Vector3d(cix));

    // What we return also depends on whether slicing is ortho or not. For ortho
    // slicing, the renderer is configured in the "Slice" coordinate system (1 unit =
    // 1 image voxel) while for oblique slicing, the renderer uses the window coordinate
    // system (1 unit = 1 screen pixel). Whatever we return needs to be in those units.
    // dispimg->TransformPhysicalPointToContinuousIndex(pt, cix);
    // return Vector3d(cix[0], cix[1], this->GetSliceIndex());
    }
}

DeformationGridModel *
GenericSliceModel
::GetDeformationGridModel()
{
  if (!m_DeformationGridModel)
    {
    m_DeformationGridModel = DeformationGridModel::New();
    m_DeformationGridModel->SetParent(this);
    }

  return m_DeformationGridModel;
}



void
GenericSliceModel
::Voxelize2DPolygonToSegmentationSlice(
    const std::vector<Vector2d> &vts2d, const std::string &undoTitle,
    bool invert, bool reverse)
{
  LabelImageWrapper *seg = m_Driver->GetSelectedSegmentationLayer();

  // build polygon
  auto z = GetCursorPositionInSliceCoordinates()[2];
  auto np = vts2d.size();

  vtkNew<vtkPoints> pts;
  pts->Allocate(np);

  vtkNew<vtkPolyData> cont_pd; // the contour polydata
  cont_pd->SetPoints(pts);
  cont_pd->Allocate(np);

  Vector3i ext_min, ext_max; // Extents of the polygon in voxel units

  // process vertices and create edges
  for (int i = 0; i < np; ++i)
    {
    Vector2d v_2d = vts2d[i]; // get a 2d vertex

    // transform point from display to image
    Vector3d x_disp, x_ref;
    x_disp[0] = v_2d[0];
    x_disp[1] = v_2d[1];
    x_disp[2] = z;

    // transform to reference space first
    x_ref = GetDisplayToImageTransform()->TransformPoint(x_disp);

    // transform the point to actual image space
    itk::ContinuousIndex<double, 3> ci_ref = to_itkContinuousIndex(x_ref), ci_vox;
    seg->TransformReferenceCIndexToWrappedImageCIndex(ci_ref, ci_vox);
    pts->InsertNextPoint(ci_vox[0], ci_vox[1], ci_vox[2]);

    // Update the extents of the object
    for(unsigned int j = 0; j < 3; j++)
      {
      int v = ci_vox[j];
      ext_min[j] = (i == 0) ? v : std::min(v, ext_min[j]);
      ext_max[j] = (i == 0) ? v : std::max(v, ext_max[j]);
      }

    // create an edge
    vtkIdType vids[2]; // two vertices
    vids[0] = i;
    vids[1] = i < np - 1 ? i + 1 : 0;
    cont_pd->InsertNextCell(VTK_LINE, 2, vids);
    }

  vtkNew<vtkContourTriangulator> fltContTri;
  fltContTri->SetInputData(cont_pd);
  fltContTri->Update();
  auto tri_pd = fltContTri->GetOutput();

  // Create a temporary RLE image for rasterization
  itk::ImageRegion<3> seg_region(to_itkIndex(ext_min), to_itkSize(1 + ext_max - ext_min));
  seg_region.Crop(seg->GetBufferedRegion());

  LabelImageWrapper::ImagePointer seg_temp = LabelImageWrapper::ImageType::New();
  auto *iseg = seg->GetModifiableImage();
  seg_temp->CopyInformation(iseg);
  seg_temp->SetRegions(seg_region);
  seg_temp->Allocate();

  // Convert the triangles into the data structure expected by scan converter and subtract
  // the lower corner since the rasterization code expects the image to start at the
  // coordinate zero
  double **varr = new double *[tri_pd->GetNumberOfCells() * 3];
  for(unsigned int i = 0; i < tri_pd->GetNumberOfCells(); i++)
    {
    for(unsigned int j = 0; j < 3; j++)
      {
      varr[i * 3 + j] = new double[3];
      tri_pd->GetPoint(tri_pd->GetCell(i)->GetPointId(j), varr[i * 3 + j]);
      for(unsigned int k = 0; k < 3; k++)
        varr[i * 3 + j][k] -= ext_min[k];
      }
    }

  // Image dimensions
  int seg_dim[3] = { (int) seg_region.GetSize()[0], (int) seg_region.GetSize()[1], (int) seg_region.GetSize()[2] };
  int w_line = seg_dim[2];

  // Get the segmentation image and create an iterator for it
  using RLEIter = itk::ImageRegionIterator<LabelImageWrapper::ImageType>;
  RLEIter it_temp(seg_temp, seg_region);

  // Create a lambda that can update pixels in an RLE image via the iterator
  auto functor = [&it_temp](auto *img, int offset)
    {
    // Go to the indexed vertex and set value to 1
    it_temp.SetIndex(img->ComputeIndex(offset));
    it_temp.Set(1);
    };

  // Actual call to the scan conversion code
  // DrawBinaryTrianglesSheetFilled(seg->GetModifiableImage(), seg_dim, varr, tri_pd->GetNumberOfCells(), functor);
  cpu_voxelizer::DrawBinaryTrianglesSheetFilled(seg_temp.GetPointer(), seg_dim, varr, tri_pd->GetNumberOfCells(), functor);

  // Update the segmentation via IRIS
  m_Driver->UpdateSegmentationWithBinarySegmentation(seg_temp, undoTitle, invert, reverse);
}

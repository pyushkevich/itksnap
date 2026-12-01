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

#ifndef GENERICSLICEMODEL_H
#define GENERICSLICEMODEL_H

#include <SNAPCommon.h>
#include <ImageCoordinateTransform.h>
#include <SNAPEvents.h>
#include <string>
#include <array>
#include <vector>
#include "AbstractModel.h"
#include "ImageWrapper.h"
#include "UIReporterDelegates.h"
#include "PropertyModel.h"


class GlobalUIModel;
class IRISApplication;
class GenericImageData;
class GenericSliceModel;
class DeformationGridModel;

// An event fired when the geometry of the slice view changes
itkEventMacro(SliceModelImageDimensionsChangeEvent, IRISEvent)
itkEventMacro(SliceModelGeometryChangeEvent, IRISEvent)


/**
 * A structure describing viewport organization in a SNAP slice view.
 * The viewport can be in a tiled state or in a main/thumbnail state.
 *
 * This class contains a list of viewports with corresponding IDs, as
 * well as the 'primary' viewport, based on which zoom computations are
 * made. The primary viewport is always the first viewport in the list
 */
struct SliceViewportLayout
{
public:
  struct SubViewport
  {
    // Size and position of the viewport
    Vector2ui pos, size;

    // Index of the associated image layer
    unsigned long layer_id;

    // Whether this is a thumbnail sub-view or a primary view
    bool isThumbnail;
  };

  // List of subviewports
  std::vector<SubViewport> vpList;
};

/**
 * What "zoom to fit" frames in a slice view. The main image, the active
 * segmentation (which defines the reference space) and the overlays may live
 * on different voxel grids, so each gives a different fit.
 */
enum ZoomFitTarget
{
  FIT_SCENE = 0,     // union of all loaded layers (full extent)
  FIT_MAIN_IMAGE,    // the main image
  FIT_SEGMENTATION,  // the active segmentation, i.e., the reference space
  FIT_TARGET_COUNT
};

/**
 * Zoom and view position at which a region fits snugly into a slice view
 */
struct OptimalViewParameters
{
  // The region being fitted, in slice coordinates
  itk::ImageRegion<3> region;

  // Number of screen pixels per mm at which the region fits
  double zoom = 0.0;

  // View center (in slice coordinates scaled by spacing) at which it fits
  Vector2d position = Vector2d(0.0);

  // Whether two fits frame the same in-plane rectangle (and thus look the same)
  bool SameInPlane(const OptimalViewParameters &o) const
  {
    for (unsigned int i = 0; i < 2; i++)
      if (region.GetIndex(i) != o.region.GetIndex(i) || region.GetSize(i) != o.region.GetSize(i))
        return false;
    return true;
  }
};

/**
  \class GenericSliceModel
  \brief Describes the state of the slice panel showing an orthogonal
  projection of a dataset in ITK-SNAP

  This class holds the state of the slice viewer widget. It contains
  information about the slice currently being shown, the mapping of
  coordinates between slice space and image space, and other bits of
  information. Ideally, you should be able to store and retrieve the
  state of this object between sessions.

  This class utilizes multiple coordinate systems, described below:

  WINDOW COORDINATE SYSTEM
  ------------------------
  This is a 2D coordinate system describing the primary viewport in the 2D
  slice window. The origin (0, 0) of this coordinate system is the bottom
  left corner of the active viewport. The upper right corner of the active
  viewport has window coordinate obtained from GetCanvasSize()

  SLICE COORDINATE SYSTEM
  -----------------------
  This is a 3D coordinate system relative to the image slice displayed in
  the window.
    x: in units of pixels along the horizontal axis of the window
    y: in units of pixels along the vertical axis of the window
    z: slice index of the currently displayed slice

  Coordinate x=0, y=0 corresponds to the (0,0) voxel in the displayed slice

  IMAGE COORDINATE SYSTEM
  -----------------------
  This is the ITK image coordinate system

  This class is meant to be used with arbitrary GUI environments. It is
  unaware of Qt, FLTK, etc.
*/
class GenericSliceModel : public AbstractModel
{
public:

  irisITKObjectMacro(GenericSliceModel, AbstractModel)

  itkEventMacro(ViewportResizeEvent, IRISEvent)

  FIRES(ModelUpdateEvent)
  FIRES(SliceModelGeometryChangeEvent)
  FIRES(ViewportResizeEvent)

  // irisDeclareEventObserver(ReinitializeEvent)

  /**
   * Initializer: takes global UI model and slice ID as input
   */
  void Initialize(GlobalUIModel *model, int index);

  /**
    Set the viewport reporter (and listen to viewport events)
    */
  void SetSizeReporter(ViewportSizeReporter *reporter);

  /**
    Get viewport reporter
    */
  irisGetMacro(SizeReporter, ViewportSizeReporter *)


  /**
    Update if necessary
    */
  virtual void OnUpdate() override;

  /**
   * Initialize the slice view with image data
   */
  void InitializeSlice(GenericImageData *data);

  /**
   * Refresh full extent region/optimal zoom without touching current view.
   * Used for registration transform updates, which fire the same event as
   * dimension changes but should not yank the user's zoom/position around.
   */
  void RefreshFullExtentRegion();

  /**
   * Reset the view parameters of the window (zoom, view position) so that
   * the given target fits in the window, and remember it as the fit target
   */
  virtual void ResetViewToFit(ZoomFitTarget target);

  /** Re-apply the fit for the current fit target */
  virtual void ResetViewToFit() { this->ResetViewToFit(m_FitTarget); }

  /** Whether the view still shows the last fit, i.e., it has not been zoomed
   * or panned since the last ResetViewToFit() */
  irisGetMacro(ViewIsFit, bool)

  /** Mark the view as showing the fit for its fit target. Used by the slice
   * coordinator after it applies a common (linked) zoom to a fitted view */
  void MarkViewAsFit() { m_ViewIsFit = true; }

  /**
   * The targets that give distinct fits in this view, in cycling order. A
   * target whose in-plane region equals that of an earlier one is skipped.
   */
  std::vector<ZoomFitTarget> GetDistinctFitTargets() const;

  /**
   * The target that the next "zoom to fit" should apply: the one after the
   * current fit target if the view is still exactly at that fit, otherwise
   * the current fit target again (re-fit after the user zoomed or panned)
   */
  ZoomFitTarget GetNextFitTarget() const;

  /** The last fit target applied */
  irisGetSetMacro(FitTarget, ZoomFitTarget)

  /**
   * Map a point in window coordinates to a point in slice coordinates
   * (Window coordinates are the ones stored in FLTKEvent.xSpace)
   */
  Vector3d MapWindowToSlice(const Vector2d &xWindow);

  /**
   * Map an offset in window coordinates to an offset in slice coordinates
   */
  Vector3d MapWindowOffsetToSliceOffset(const Vector2d &xWindowOffset);

  /**
   * Map a point in slice coordinates to a point in window coordinates
   * (Window coordinates are the ones stored in FLTKEvent.xSpace)
   */
  Vector2d MapSliceToWindow(const Vector3d &xSlice);

  /**
   * Get the corners of the slide in window coordinates
   */
  std::pair<Vector2d, Vector2d> GetSliceCornersInWindowCoordinates() const;

  /**
   * Map a point in slice coordinates to a point in PHYISCAL window coordinates
   */
  Vector2d MapSliceToPhysicalWindow(const Vector3d &xSlice);

  /**
   * Map a point in PHYISCAL window coordinates to a point in slice coordinates
   */
  Vector3d MapPhysicalWindowToSlice(const Vector2d &uvPhysical);

  /**
   * Map a point in slice coordinates to a point in the image coordinates
   */
  Vector3d MapSliceToImage(const Vector3d &xSlice);

  /**
   * Map a point in slice coordinates to a point in image physical coordinates
   * (the ITK LPS coordinate system)
   */
  Vector3d MapSliceToImagePhysical(const Vector3d &xSlice);

  /**
   * Map a point in image physical coordinates to a point in slice coordinates
   */
  Vector3d MapImagePhysicalToSlice(const Vector3d &xSlice);

  /**
   * Map a point in image coordinates to slice coordinates
   */
  Vector3d MapImageToSlice(const Vector3d &xImage);

  /**
   * Map a point in the voxel coordinates of the main image to slice
   * coordinates, and back. "Image coordinates" in MapImageToSlice are the
   * voxel coordinates of the reference space (the active segmentation),
   * which may be a different grid. These methods are used for annotations,
   * which are stored in main image voxel coordinates. Both use the same
   * convention as MapImageToSlice, i.e., voxel k spans [k, k+1).
   */
  Vector3d MapMainImageToSlice(const Vector3d &xMain);
  Vector3d MapSliceToMainImage(const Vector3d &xSlice);

  /**
   * Get the cursor position in slice coordinates, shifted to the center
   * of the voxel
   */
  Vector3d GetCursorPositionInSliceCoordinates();

  /**
   * Get the slice index for this window. This is the cursor position along
   * the slice axis, in reference space voxels. It can be negative, or not
   * less than GetNumberOfSlices(), when the cursor is in a part of the scene
   * that lies outside of the reference space.
   */
  int GetSliceIndex();

  /**
   * Get the model that handles slice index information
   */
  irisGetMacro(SliceIndexModel, AbstractRangedIntProperty *)

  /**
   * Get the model that handles text display of slice index ("128 of 256")
   */
  irisGetMacro(SliceIndexTextModel, AbstractSimpleStringProperty *)

  /**
   * Get the model than handles the selected component (timepoint) in the
   * currently selected image
   */
  irisRangedPropertyAccessMacro(CurrentComponentInSelectedLayer, unsigned int)

  /**
   * Set the index of the slice in the current view. This method will
   * update the cursor in the IRISApplication object
   */
  void UpdateSliceIndex(int newIndex);

  /**
   * Get the number of slices available in this view
   */
  unsigned int GetNumberOfSlices() const;

  /** Return the image axis along which this window shows slices */
  size_t GetSliceDirectionInImageSpace()
    { return m_ImageAxes[2]; }

  /**
   * Whether a given image-space position lies on a slice (along this view's
   * slice direction) that falls within the reference space's bounds. The
   * cursor may be outside of the reference space (i.e. the active
   * segmentation), and drawing tools can only be applied when this holds.
   */
  bool IsSliceInReferenceSpace(const Vector3i &xImage);

  /** Return the offset from the center of the viewport to the cursor position
   * in slice units (#voxels * spacing). This is used to synchronize panning
   * across SNAP sessions */
  Vector2d GetViewPositionRelativeToCursor();

  /** Set the offset from the center of the viewport to the cursor position */
  void SetViewPositionRelativeToCursor(Vector2d offset);

  /** Center the view on the image crosshairs */
  void CenterViewOnCursor();

  /** Set the zoom factor (number of pixels on the screen per millimeter in
   * image space */
  void SetViewZoom(double zoom);

  /** Set the zoom factor in logical units (accounting for Retina displays) */
  void SetViewZoomInLogicalPixels(double zoom);

  /**
   * Set the zoom in logical pixels, keeping the cursor in the same place on
   * the screen if it is in view. If it is not, the center of the view stays
   * where it is. This is used by the zoom in and zoom out shortcuts.
   */
  void SetViewZoomInLogicalPixelsKeepingCursor(double zoom);

  /**
   * Pan the view by a fraction of its size. For example, (0.1, 0) moves the
   * view to the right by a tenth of its width, so the image moves left, like
   * when scrolling.
   */
  void PanViewByFraction(const Vector2d &fraction);

  /** Get the zoom factor (number of pixels on the screen per millimeter in
   * image space */
  irisGetMacro(ViewZoom,double)

  /** Get the logical zoom factor (for retina-style displays) */
  double GetViewZoomInLogicalPixels() const;

  /** Computes the zoom that gives the best fit for the window */
  void ComputeOptimalZoom();

  /** Optimal zoom/position (best fit) for a given target */
  const OptimalViewParameters &GetOptimalView(ZoomFitTarget target) const
  {
    return m_OptimalViews[target];
  }

  /** Optimal zoom (best fit) of the reference space, i.e., active segmentation */
  double GetOptimalZoom() const { return m_OptimalViews[FIT_SEGMENTATION].zoom; }

  /** Set the zoom management flag */
  irisSetMacro(ManagedZoom,bool)

  /** Set the view position **/
  void SetViewPosition(Vector2d pos);

  /** Get the view position **/
  irisGetMacro(ViewPosition, Vector2d)

  /** Get the slice spacing in the display space orientation */
  virtual Vector3d GetReferenceSpaceSpacing() const;

  /** Get the size of the reference space region */
  virtual Vector3i GetReferenceSpaceSize() const;

  /** Get the reference space region in local coordinate frame */
  irisGetMacro(FullExtentRegion, itk::ImageRegion<3>);

  /** Get the full extent region in local coordinate frame */
  irisGetMacro(ReferenceSpaceRegion, itk::ImageRegion<3>);

  /** Get the corners of the reference space rectangle in slice coordinates */
  std::pair<Vector2d, Vector2d> GetReferenceSpaceCorners() const;

  /** The id (slice direction) of this slice model */
  irisGetMacro(Id, int)

  /** Get the physical size of the window (updated from widget via events) */
  Vector2ui GetSize();

  /** Get the physical size of the window (updated from widget via events) */
  Vector2ui GetSizeInLogicalPixels();

  /**
   * Get the size of the canvas on which the slice will be rendered. When the
   * view is in tiled mode, this reports the size of one of the tiles. When the
   * new is in main/thumbnail mode, this reports the size of the main view
   */
  Vector2ui GetCanvasSize() const;

  /**
   * Whether rendering in tiled mode
   */
  bool IsTiling() const;

  /**
   * Has the slice model been initialized with image data? This is false as
   * soon as the main image is unloaded: the model only processes the events
   * about it later, and until then the slice views can still get mouse and
   * paint events, which must not read the cursor of the unloaded data.
   */
  bool IsSliceInitialized() const;

  irisGetMacro(ParentUI, GlobalUIModel *)
  irisGetMacro(Driver, IRISApplication *)

  irisGetMacro(ImageData, GenericImageData *)

  irisGetMacro(ZoomThumbnailPosition, Vector2i)
  irisGetMacro(ZoomThumbnailSize, Vector2i)
  irisGetMacro(ThumbnailZoom, double)

  irisGetMacro(ImageToDisplayTransform, const ImageCoordinateTransform *)
  irisGetMacro(DisplayToAnatomyTransform, const ImageCoordinateTransform *)
  irisGetMacro(DisplayToImageTransform, const ImageCoordinateTransform *)

  irisGetMacro(ViewportLayout, const SliceViewportLayout &)

  /**
   * Get the viewport for decoration. This is either the entire viewport,
   * or when the viewport is broken into thumbnail part and main part, the
   * main part
   */
  void GetNonThumbnailViewport(Vector2ui &pos, Vector2ui &size);

  /**
   * Get the image layer for a context menu request, or NULL if requesting a
   * context menu at a position should not be possible. TODO: this is kind of
   * a weird place to house this code.
   */
  ImageWrapperBase *GetThumbnailedLayerAtPosition(int x, int y);

  /**
   * Get the layer that is in context for a position in the window. This can be
   * a thumbnail layer or a regular layer. The third parameter is a boolean flag
   * indicating whether the layer is a thumbnail or not.
   */
  ImageWrapperBase *GetContextLayerAtPosition(int x, int y, bool &outIsThumbnail);

  /** Get the layer in a given tile, when using tiled views */
  ImageWrapperBase *GetLayerForNthTile(int row, int col);

  /** This method computes the thumbnail properties (size, zoom) */
  void ComputeThumbnailProperties();

  // Check whether the thumbnail should be drawn or not
  bool IsThumbnailOn();

  /** A model representing the ID of the layer over which the mouse is hovering */
  irisSimplePropertyAccessMacro(HoveredImageLayerId, unsigned long)

  /** Whether the hovered image layer id is shown in thumbnail mode */
  irisSimplePropertyAccessMacro(HoveredImageIsThumbnail, bool)

  /** Get the viewport corresponding to the hovered layer */
  const SliceViewportLayout::SubViewport *GetHoveredViewport();

  /**
    Merges a binary segmentation drawn on a slice into the main
    segmentation in SNAP. Returns the number of voxels changed.

    This method might be better placed in IRISApplication
   */
  unsigned int MergeSliceSegmentation(
        itk::Image<unsigned char, 2> *drawing);

  Vector3d ComputeGridPosition(const Vector3d &disp_pix,
                               const itk::Index<2> &slice_index,
                               ImageWrapperBase *vecimg);

  DeformationGridModel *GetDeformationGridModel();

  /**
   * Voxelize a 2d polygon (represented by list of 2d vertices) into
   * the segmentation slice of this model
   * if invert == true, draw foreground within the polygon and backgournd outside
   * if reverse = true, draw background with within the polygon
   */
  void Voxelize2DPolygonToSegmentationSlice(
      const std::vector<Vector2d> &vts2d, const std::string &undoTitle,
      bool invert = false, bool reverse = false);


protected:

  GenericSliceModel();
  ~GenericSliceModel();

  // Parent (where the global UI state is stored)
  GlobalUIModel *m_ParentUI = nullptr;

  // Top-level logic object
  IRISApplication *m_Driver = nullptr;

  // Pointer to the image data
  GenericImageData *m_ImageData = nullptr;

  // Viewport size reporter (communicates with the UI about viewport size)
  ViewportSizeReporter *m_SizeReporter = nullptr;

  // Description of how the main viewport is divided into parts
  SliceViewportLayout m_ViewportLayout;

  // Window id, equal to the direction in display space along which the
  // window shows slices
  int m_Id;

  // The index of the image space axes corresponding to the u,v,w of the
  // window (computed by applying a transform to the DisplayAxes)
  int m_ImageAxes[3];

  // The transform from image coordinates to display coordinates
  SmartPtr<ImageCoordinateTransform> m_ImageToDisplayTransform;

  // The transform from display coordinates to image coordinates
  SmartPtr<ImageCoordinateTransform> m_DisplayToImageTransform;

  // The transform from display coordinates to patient coordinates
  SmartPtr<ImageCoordinateTransform> m_DisplayToAnatomyTransform;

  // Reference space region in the display coordinate orientation, i.e.,
  // x is display left/right, y is display down/up, z is display slice direction
  itk::ImageRegion<3> m_ReferenceSpaceRegion;

  // Full scene extent region in the display coordinate orientation
  itk::ImageRegion<3> m_FullExtentRegion;

  // Main image region in the display coordinate orientation
  itk::ImageRegion<3> m_MainImageRegion;

  // Pixel dimensions for the slice.  (the third component is the pixel
  // width in the slice direction)
  Vector3d m_RefSpaceSpacing;

  // Position of visible window center in slice space coordinates
  Vector2d m_ViewPosition;

  // Position of the visible window center in world coordinates, stored in
  // order to minimize workspace jerking when the reference space changes
  Vector3d m_ViewPositionInWorldSpace;

  // Compute the view position in world space
  void UpdateViewPositionInWorldSpace();

  // Set view position based on currently stored world space position
  void RestoreViewPositionInWorldSpace();

  // The number of screen pixels per mm of image
  double m_ViewZoom;

  // Zoom and view position at which each fit target fits snugly in the window
  std::array<OptimalViewParameters, FIT_TARGET_COUNT> m_OptimalViews;

  // The last fit target applied by "zoom to fit"
  ZoomFitTarget m_FitTarget = FIT_SCENE;

  // Whether the view has not been zoomed or panned since the last fit. This
  // is tracked explicitly rather than by comparing zoom levels, because the
  // optimal zoom levels get recomputed (e.g. on resize) after a fit
  bool m_ViewIsFit = false;

  // Compute the main image region in slice coordinates
  void UpdateMainImageRegion();

  // Flag indicating whether the window's zooming is managed externally
  // by the SliceWindowCoordinator
  bool m_ManagedZoom;

  // The default screen margin (area into which we do not paint) at
  // least in default zoom
  unsigned int m_Margin;

  // The position and size of the zoom thumbnail. These are in real pixel
  // units on retina screens, not logical pixels.
  Vector2i m_ZoomThumbnailPosition, m_ZoomThumbnailSize;

  // The zoom level in the thumbnail
  double m_ThumbnailZoom;

  // State of the model (whether it's been initialized)
  bool m_SliceInitialized;

  /** Hovered over layer id */
  SmartPtr<ConcreteSimpleULongProperty> m_HoveredImageLayerIdModel;
  SmartPtr<ConcreteSimpleBooleanProperty> m_HoveredImageIsThumbnailModel;

  /** Access the next window in the slice pipeline */
  GenericSliceModel *GetNextSliceWindow();

  SmartPtr<AbstractRangedIntProperty> m_SliceIndexModel;
  bool GetSliceIndexValueAndDomain(int &value, NumericValueRange<int> *domain);
  void SetSlideIndexValue(int value);

  SmartPtr<AbstractRangedUIntProperty> m_CurrentComponentInSelectedLayerModel;
  bool GetCurrentComponentInSelectedLayerValueAndDomain(unsigned int &value, NumericValueRange<unsigned int> *domain);
  void SetCurrentComponentInSelectedLayerValue(unsigned int value);

  SmartPtr<AbstractSimpleStringProperty> m_SliceIndexTextModel;
  bool GetSliceIndexTextValue(std::string &value);

  SmartPtr<DeformationGridModel> m_DeformationGridModel;

  /** Computes the zoom that gives the best fit for the window */
  std::tuple<double, Vector2d> ComputeOptimalZoomInternal(const itk::ImageRegion<3> &region);

  /** Update the state of the viewport based on current layout settings */
  void UpdateViewportLayout();
  void UpdateUpstreamViewportGeometry();
  void UpdateUpstreamThumbnailViewportGeometry();
};

#endif // GENERICSLICEMODEL_H

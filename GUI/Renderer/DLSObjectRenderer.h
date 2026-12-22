#ifndef DLSOBJECTRENDERER_H
#define DLSOBJECTRENDERER_H

#include "GenericSliceRenderer.h"
#include "DLSMask.h"

class GenericSliceModel;
class OpenGLAppearanceElement;

/**
  Draws the AI brush's objects (#217) on a slice view: the selected object's
  outline, and the object a click would select (under the mouse), filled and
  outlined. The colors are in SNAPAppearanceSettings (DLS_OBJECT_SELECTED,
  DLS_OBJECT_HOVER). All of it has the opacity of the segmentation, so it is
  hidden along with the segmentation. Also, for the AI brush and lasso with
  any model, what was drawn while the server works on it.

  It works for both the AI brush and the AI lasso, and gets what to draw from
  DLSObjectInteractionModel and DLSSimpleInteractionModel, so all it needs is
  the slice view it draws in.

  The masks are 3D; for each one we work out the voxels in the slice shown,
  as rectangles to fill (runs along the rows of the slice) and the edges
  between voxels in and out of the mask, and keep them until the mask or the
  slice changes. The voxels are read from the mask's runs in that slice, so
  this takes time in proportion to what is shown rather than to the size of
  the mask's box.
  */
class DLSObjectRenderer : public SliceRendererDelegate
{
public:
  irisITKObjectMacro(DLSObjectRenderer, SliceRendererDelegate)

  /** Draw the selected object, the hover and the drawing in progress over
      the tile of a layer */
  void RenderOverTiledLayer(AbstractRenderContext *context,
                            ImageWrapperBase         *base_layer,
                            const SubViewport        &vp) override;

  /** The slice view we draw in */
  irisGetSetMacro(Model, GenericSliceModel *)

  // A mask cut by the slice shown, in slice coordinates
  struct SliceCut
  {
    // What it was made from: the mask (masks that share their runs are the
    // same mask; we hold on to the runs, so that they can't be confused with
    // runs made later at the same address), and the slice and its geometry
    itk::SmartPointer<const DLSMask::RLEMaskImage> runs;
    size_t count = 0;
    int slice = 0;
    const void *transform = nullptr;
    itk::ModifiedTimeType transform_time = 0;

    // Rectangles to fill (x, y, width; one voxel high) and edges (pairs of
    // points)
    std::vector<Vector3d> rects;
    AbstractRenderContext::VertexVector edges;
  };

  /**
    Work out the cut of a mask by the slice a slice view shows: its rectangles
    and edges (the rest of the cut is left alone). Public for the tests
    */
  static void ComputeCut(const DLSMask &mask, GenericSliceModel *sm, SliceCut &cut);

protected:
  DLSObjectRenderer() {}
  virtual ~DLSObjectRenderer() {}

  // Update the cut of a mask by the slice shown, if it is out of date
  void UpdateCut(const DLSMask &mask, SliceCut &cut);

  // Draw a cut with the line width and type of an appearance element, in the
  // given color and opacity
  void DrawCut(AbstractRenderContext *context, const SliceCut &cut,
               const OpenGLAppearanceElement *elt,
               const Vector3d &rgb, double alpha, bool fill);

  // Draw the drawing the server is working on, in the active label's color
  void DrawDrawingCut(AbstractRenderContext *context, bool foreground);

  // The slice view, and the cuts of the three things we draw, which are
  // kept from one draw to the next (see UpdateCut)
  GenericSliceModel *m_Model = nullptr;
  SliceCut m_SelectedCut, m_HoverCut, m_DrawingCut;
};

#endif // DLSOBJECTRENDERER_H

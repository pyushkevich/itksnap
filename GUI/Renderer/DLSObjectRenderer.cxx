#include "DLSObjectRenderer.h"
#include "DLSObjectInteractionModel.h"
#include "DLSSimpleInteractionModel.h"
#include "GenericSliceModel.h"
#include "GlobalUIModel.h"
#include "SNAPAppearanceSettings.h"
#include <vtkPen.h>
#include <cmath>

void
DLSObjectRenderer::RenderOverTiledLayer(AbstractRenderContext *context,
                                        ImageWrapperBase *,
                                        const SubViewport        &vp)
{
  if (!m_Model || vp.isThumbnail)
    return;

  // Everything here goes with the segmentation, and is hidden along with it
  // (e.g., with the S key)
  IRISApplication *app = m_Model->GetDriver();
  double seg_alpha = app->GetGlobalState()->GetSegmentationAlpha();
  if (seg_alpha <= 0)
    return;

  // The AI brush and lasso don't paint what is drawn, so we show it while it
  // is drawn and while the server works on it, until the result comes in. It
  // is only shown in the view it is drawn in
  GlobalUIModel *ui = m_Model->GetParentUI();
  DLSObjectInteractionModel *objects = ui->GetDLSObjectInteractionModel();
  for (DLSInteractionModel *dls : { (DLSInteractionModel *)objects,
                                    (DLSInteractionModel *)ui->GetDLSSimpleInteractionModel() })
  {
    const DLSMask *drawing = dls->GetDrawingInProgress();
    if (drawing && dls->GetDrawingView() == m_Model->GetId())
    {
      this->UpdateCut(*drawing, m_DrawingCut);
      this->DrawDrawingCut(context, dls->IsDrawingInProgressForeground());
    }
  }

  // The rest only while the AI brush or lasso is in use with a deep learning
  // model that works with objects
  if (ui->GetActiveDLSInteractionModel() != objects)
    return;

  auto *as = ui->GetAppearanceSettings();

  // The object a click would select, filled and outlined, in the view the
  // mouse is in. It is never the selected object, so the two don't overlap
  const auto *elt_hover = as->GetUIElement(SNAPAppearanceSettings::DLS_OBJECT_HOVER);
  const DLSMask *hover = objects->GetHoverMask(m_Model->GetId());
  if (hover && elt_hover->GetVisibilityFlag())
  {
    this->UpdateCut(*hover, m_HoverCut);
    this->DrawCut(context, m_HoverCut, elt_hover, elt_hover->GetColor(),
                  seg_alpha * elt_hover->GetAlpha(), true);
  }

  // The selected object, outlined
  const auto *elt_sel = as->GetUIElement(SNAPAppearanceSettings::DLS_OBJECT_SELECTED);
  const DLSMask *selected = objects->GetSelectedMask();
  if (selected && elt_sel->GetVisibilityFlag())
  {
    this->UpdateCut(*selected, m_SelectedCut);
    this->DrawCut(context, m_SelectedCut, elt_sel, elt_sel->GetColor(),
                  seg_alpha * elt_sel->GetAlpha(), false);
  }
}

void
DLSObjectRenderer::UpdateCut(const DLSMask &mask, SliceCut &cut)
{
  GenericSliceModel *sm = m_Model;
  const ImageCoordinateTransform *i2d = sm->GetImageToDisplayTransform();

  // The slice shown, in display voxels (the cursor is at a voxel's center)
  int slice = (int) std::floor(sm->GetCursorPositionInSliceCoordinates()[2]);

  // Nothing to do if the mask and the slice are the ones we have
  const DLSMask::RLEMaskImage *runs = mask.GetRLEImage();
  if (cut.runs == runs && cut.count == mask.GetCount() && cut.slice == slice &&
      cut.transform == i2d && cut.transform_time == i2d->GetMTime())
    return;
  cut.runs = runs;
  cut.count = mask.GetCount();
  cut.slice = slice;
  cut.transform = i2d;
  cut.transform_time = i2d->GetMTime();
  ComputeCut(mask, sm, cut);
}

void
DLSObjectRenderer::ComputeCut(const DLSMask &mask, GenericSliceModel *sm, SliceCut &cut)
{
  const ImageCoordinateTransform *i2d = sm->GetImageToDisplayTransform();
  const ImageCoordinateTransform *d2i = sm->GetDisplayToImageTransform();
  int slice = (int) std::floor(sm->GetCursorPositionInSliceCoordinates()[2]);
  cut.rects.clear();
  cut.edges.clear();
  if (mask.IsEmpty())
    return;

  // The mask's bounding box in display space: the corners of the box, mapped
  const auto &bb = mask.GetBoundingBox();
  Vector3d c0 = i2d->TransformPoint(to_double(bb.GetIndex()));
  Vector3d c1 = i2d->TransformPoint(to_double(bb.GetIndex()) + to_double(bb.GetSize()));
  int lo[3], hi[3];
  for (unsigned int d = 0; d < 3; d++)
  {
    lo[d] = (int) std::floor(std::min(c0[d], c1[d]) + 0.5);
    hi[d] = (int) std::floor(std::max(c0[d], c1[d]) + 0.5);
  }
  if (slice < lo[2] || slice >= hi[2])
    return;

  // Which voxels of the slice (within the box) are in the mask; the grid has
  // a border of voxels out of the mask, so that edges are found at its sides
  int nu = hi[0] - lo[0], nv = hi[1] - lo[1];
  std::vector<unsigned char> grid((nu + 2) * (nv + 2), 0);
  auto at = [&](int u, int v) -> unsigned char & { return grid[(v + 1) * (nu + 2) + (u + 1)]; };

  // The slice is one voxel thick along the image axis the view slices along.
  // We find that slice in image space, and read the mask's runs in it. A run
  // goes along the image's x axis, which is one of the slice's axes (the AI
  // tools are only used when the slices are along the image axes), so each
  // voxel of a run is one step further along the slice
  unsigned int axis = (unsigned int) sm->GetSliceDirectionInImageSpace();
  Vector3d corner = d2i->TransformPoint(Vector3d(lo[0] + 0.5, lo[1] + 0.5, slice + 0.5));
  DLSMask::RegionType in_slice = mask.GetBoundingBox();
  in_slice.SetIndex(axis, (itk::IndexValueType) std::floor(corner[axis]));
  in_slice.SetSize(axis, 1);
  Vector3d step = i2d->TransformVector(Vector3d(1.0, 0.0, 0.0));
  mask.ForEachRun(in_slice, [&](const itk::Index<3> &start, size_t length) {
    Vector3d p = i2d->TransformPoint(to_double(start) + Vector3d(0.5));
    for (size_t i = 0; i < length; i++, p += step)
    {
      int u = (int) std::floor(p[0]) - lo[0], v = (int) std::floor(p[1]) - lo[1];
      if (u >= 0 && u < nu && v >= 0 && v < nv)
        at(u, v) = 1;
    }
  });

  // Runs along the rows, and the sides of voxels in the mask that face voxels
  // out of it. Voxel (u, v) spans [u, u+1) x [v, v+1) in slice coordinates
  for (int v = 0; v < nv; v++)
  {
    double y = lo[1] + v;
    for (int u = 0; u < nu; u++)
    {
      if (!at(u, v))
        continue;
      double x = lo[0] + u;
      if (u == 0 || !at(u - 1, v))
      {
        int w = 1;
        while (u + w < nu && at(u + w, v))
          w++;
        cut.rects.push_back(Vector3d(x, y, w));
      }
      if (!at(u - 1, v))
        cut.edges.insert(cut.edges.end(), { Vector2d(x, y), Vector2d(x, y + 1) });
      if (!at(u + 1, v))
        cut.edges.insert(cut.edges.end(), { Vector2d(x + 1, y), Vector2d(x + 1, y + 1) });
      if (!at(u, v - 1))
        cut.edges.insert(cut.edges.end(), { Vector2d(x, y), Vector2d(x + 1, y) });
      if (!at(u, v + 1))
        cut.edges.insert(cut.edges.end(), { Vector2d(x, y + 1), Vector2d(x + 1, y + 1) });
    }
  }
}

void
DLSObjectRenderer::DrawDrawingCut(AbstractRenderContext *context, bool foreground)
{
  // In the color of the active label, as it was drawn: filled if it painted,
  // outlined if it erased. A drawing that painted only has the voxels painting
  // would change (see DLSInteractionModel::GetDrawingInProgress), so filling
  // them the way the segmentation is shown (the label's opacity times the
  // overall opacity) makes them look as they would painted
  IRISApplication *app = m_Model->GetDriver();
  GlobalState *gs = app->GetGlobalState();
  ColorLabel cl = app->GetColorLabelTable()->GetColorLabel(gs->GetDrawingColorLabel());
  Vector3d rgb = cl.GetRGBAsDoubleVector();
  double alpha = gs->GetSegmentationAlpha();

  if (foreground)
  {
    // A label hidden in all windows wouldn't show painted either
    if (!cl.IsVisible())
      return;
    alpha *= cl.GetAlpha() / 255.0;
    context->SetPenLineType(vtkPen::NO_PEN);
    context->SetBrush(rgb, alpha);
    for (const auto &r : m_DrawingCut.rects)
      context->FillRect(r[0], r[1], r[2], 1.0);
  }
  else if (!m_DrawingCut.edges.empty())
  {
    context->SetPenLineType(vtkPen::SOLID_LINE);
    context->SetPenColor(rgb, alpha);
    context->SetPenWidth(1.0);
    context->DrawLines(m_DrawingCut.edges);
  }
}

void
DLSObjectRenderer::DrawCut(AbstractRenderContext *context, const SliceCut &cut,
                           const OpenGLAppearanceElement *elt,
                           const Vector3d &rgb, double alpha, bool fill)
{
  if (fill && !cut.rects.empty())
  {
    // The fill is the outline's color, lighter
    context->SetPenLineType(vtkPen::NO_PEN);
    context->SetBrush(rgb, 0.45 * alpha);
    for (const auto &r : cut.rects)
      context->FillRect(r[0], r[1], r[2], 1.0);
  }

  if (!cut.edges.empty())
  {
    // The line width and type from the appearance settings, our color
    context->SetPenAppearance(*elt);
    context->SetPenColor(rgb, alpha);
    context->DrawLines(cut.edges);
  }
}

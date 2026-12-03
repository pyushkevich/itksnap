#ifndef PAINTBRUSHMODEL_H
#define PAINTBRUSHMODEL_H

#include "AbstractModel.h"
#include "GlobalState.h"
#include <vtkSmartPointer.h>
#include <vtkPoints2D.h>

class GenericSliceModel;
class BrushWatershedPipeline;
class DLSInteractionModel;
class DLSMask;

class PaintbrushModel : public AbstractModel
{
public:
  irisITKObjectMacro(PaintbrushModel, AbstractModel)

  itkEventMacro(PaintbrushMovedEvent, IRISEvent)

  irisGetSetMacro(Parent, GenericSliceModel *)

  irisIsMacro(MouseInside)

  FIRES(PaintbrushMovedEvent)

  bool ProcessPushEvent(const Vector3d &xSlice, const Vector2ui &gridCell, bool reverse_mode);
  bool ProcessDragEvent(const Vector3d &xSlice,
                        const Vector3d &xSliceLast,
                        double          pixelsMoved,
                        bool            release);

  bool ProcessMouseMoveEvent(const Vector3d &xSlice);
  bool ProcessMouseLeaveEvent();

  void AcceptAtCursor();

  // Get the location in slice coordinates where the center of the paintbrush
  // should be rendered
  Vector3d GetCenterOfPaintbrushInSliceSpace();

  // Get whether main image has been transformed
  bool HasMainImageTransformed();

  /** The interaction model for the AI brush's deep learning model, or
      nullptr if the brush isn't in AI mode */
  DLSInteractionModel *GetActiveDLSInteractionModel();

  /** Set at each press: the add modifier (Shift) adds to the selected object
      without asking */
  irisSetMacro(AddModifier, bool)

  /** Whether the pick modifier (Ctrl/Cmd) is held, set as the mouse moves
      and the key goes up or down: objects of all labels can be picked then,
      so they are all highlighted */
  void SetPickModifier(bool value);

  /**
    The object of the AI brush that a click under the mouse would select (or
    pick, with the pick modifier), for the highlight; nullptr if there is none,
    or the brush doesn't work with objects
    */
  const DLSMask *GetDLSHoverMask();

  /** Ctrl/Cmd+click with the AI brush: select the object under the mouse
      and make its label active. Returns false if the AI brush doesn't work
      with objects, so that the click picks a label instead */
  bool PickDLSObject(const Vector3d &xSlice);

  bool TestInside(const Vector2d &x, const PaintbrushSettings &ps);
  bool TestInside(const Vector3d &x, const PaintbrushSettings &ps);

  /**
   * The outline of the brush in slice coordinates, relative to the center of
   * the brush (GetCenterOfPaintbrushInSliceSpace). It is computed from the
   * brush settings and the reference space spacing, and recomputed when these
   * change. It is drawn by the renderer, and painted when the main image is
   * transformed (non-orthogonal slicing).
   */
  const std::vector<Vector2d> &GetBrushOutline();

protected:
  // Whether we are inverting the paintbrush when drawing
  bool m_ReverseMode;

  // Mouse position in voxel coordinates
  Vector3i  m_MousePosition;

  // Where the last press was (where a stroke started), and the add modifier
  Vector3i  m_PressPosition;
  bool m_AddModifier = false;
  bool m_PickModifier = false;
  bool      m_MouseInside;

  // The voxels the AI brush went over (offsets in the segmentation), which make
  // the scribble. Not what was painted, which leaves out voxels that already
  // had the label, e.g., where the stroke goes over the selected object
  std::vector<size_t> m_DLSStroke;

  // Mouse position in slice coordinates from which we need to draw the
  // next segment
  Vector3d m_LastApplyX;

  // Layer over which the drawing operation started
  unsigned long m_ContextLayerId;

  // Whether the push operation was in a paintable location
  bool m_IsEngaged;

  PaintbrushModel();
  virtual ~PaintbrushModel();

  Vector3d ComputeOffset();
  void     ComputeMousePosition(const Vector3d &xSlice);

  bool ApplyBrush(bool reverse_mode, bool dragging, bool release);
  void CommitDrawing();

  // Get the effective paintbrush settings, which may differ from the global ones
  // depending on deep learning mode
  PaintbrushSettings GetEffectivePaintbrushSettings();

  GenericSliceModel      *m_Parent;
  BrushWatershedPipeline *m_Watershed;

  // The brush outline, and the settings and spacing it was computed for
  std::vector<Vector2d> m_BrushOutline;
  PaintbrushSettings    m_BrushOutlineSettings;
  Vector3d              m_BrushOutlineSpacing;

  // Append a vertex to the outline, skipping duplicate and collinear points
  void InsertWithCollinearCheck(const Vector2d &head);

  // Apply brush logic if main is transformed
  // Returns true if changes were made
  bool ApplyBrushByPolygonRasterization(bool reverse_mode, bool dragging);

  friend class PaintbrushRenderer;

};

#endif // PAINTBRUSHMODEL_H

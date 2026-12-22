#ifndef SLICEWINDOWINTERACTIONDELEGATEWIDGET_H
#define SLICEWINDOWINTERACTIONDELEGATEWIDGET_H

#include <QtInteractionDelegateWidget.h>

class ImageWrapperBase;

class SliceWindowInteractionDelegateWidget : public QtInteractionDelegateWidget
{
  Q_OBJECT

public:
  explicit SliceWindowInteractionDelegateWidget(QWidget *parent, QWidget *canvasWidget);

  irisSetMacro(ParentModel, GenericSliceModel *)

  // Whether this mode lets Option+click (Alt+click elsewhere) through to the
  // crosshairs mode behind it, so that the click moves the cursor
  bool GetPassCursorClicks() const { return m_PassCursorClicks; }

  // In the modes that pass cursor clicks, the events of an Option+click, and
  // of the drag that follows it, go on to the next mode in the chain (the
  // crosshairs mode) instead of to this one
  virtual bool eventFilter(QObject *obj, QEvent *ev) override;

protected:

  // The modes that draw or edit with the left button set this, so that the
  // cursor can be moved with Option+click without leaving them
  bool m_PassCursorClicks = false;

  // Whether a mouse press is an Option+click (Alt+click), i.e., the left
  // button with the Alt modifier and no other modifiers
  static bool IsCursorClick(QMouseEvent *ev);

  // Set from an Option+click until its button is released
  bool m_CursorClickInProgress = false;

  // We override this method from parent class in order to handle the fact
  // that a slice view may have multiple cells and thus multiple viewports
  virtual Vector3d GetEventWorldCoordinates(QMouseEvent *ev, bool flipY) override;

  // Get the upstream widget that is being assisted by this delegate
  QWidget *GetClientWidget() const;

  // Set cursor in the parent widget
  virtual void setCursor(const QCursor &cursor);

  // Grab gesture
  virtual void grabGesture(const Qt::GestureType &gesture);

  // Mouse tracking
  virtual void setMouseMotionTracking(bool on);

  // Check visibility
  bool isClientVisible();

  // Update client widget
  void updateClient();

  // Slice coordinates of the event
  Vector3d m_LastPressXSlice, m_XSlice;

  // The cell in which the last press was generated
  Vector2ui m_LastPressLayoutCell;

  // Whether the current position of the mouse corresponds to a layer
  ImageWrapperBase *m_HoverOverLayer;

  // Whether the layer that is hovered over is displayed as a thumbnail
  bool m_HoverOverLayerIsThumbnail;

  // Parent model
  GenericSliceModel *m_ParentModel;

  // Parent widget
  QWidget *m_ParentWidget;

  void preprocessEvent(QEvent *ev) override;
  void postprocessEvent(QEvent *ev) override;

  bool IsMouseOverLayerThumbnail();
  bool IsMouseOverFullLayer();

  // Ctrl+click (Cmd+click on the Mac) picks the active label from the voxel
  // under the mouse, and Shift+Ctrl+click picks the paint over label (#208)
  enum LabelPickKind { NO_LABEL_PICK, PICK_ACTIVE_LABEL, PICK_PAINT_OVER };

  // Which label, if any, a mouse press should pick
  LabelPickKind GetLabelPickKind(QMouseEvent *ev);

  // Which label, if any, a click with these modifiers would pick. This is also
  // used to tell whether the pick modifier is held as the mouse moves
  static LabelPickKind GetLabelPickKind(Qt::KeyboardModifiers mods);

  // When the AI brush or lasso works with objects, Esc deselects the selected
  // object. Returns true if the key was used that way, and then the event is
  // accepted
  bool DeselectDLSObjectOnEscape(QKeyEvent *ev);

  // When the AI brush or lasso works with objects, the region a click would
  // select is highlighted (see DLSObjectInteractionModel::SetHover), and the
  // mouse cursor becomes a pointing hand over it. The brush and the lasso call
  // this as the mouse moves, with the voxel a click would select, and with
  // active set to false when nothing should be highlighted (e.g., the mouse
  // left the view, or the user is drawing). The pick modifier (Ctrl/Cmd), which
  // highlights objects of any label, is read from the modifiers
  void UpdateDLSHover(bool active, const Vector3i &voxel, Qt::KeyboardModifiers mods);

  // The same, when only the modifiers changed (a key went up or down)
  void UpdateDLSHoverModifiers(Qt::KeyboardModifiers mods);

  // The last hover, and whether the pointing hand is shown
  bool m_DLSHoverActive = false;
  Vector3i m_DLSHoverVoxel;
  bool m_DLSHoverCursorShown = false;

  // Pick a label at the voxel at the given slice coordinates (where the mouse
  // is or was pressed). Clicks outside of the image don't pick anything
  void PickLabelAt(LabelPickKind kind, const Vector3d &xSlice);

  // The same for the AI brush and lasso. When they work with objects,
  // Ctrl/Cmd+click picks the object under the mouse, and with it its label
  // (unless objects is false, e.g., while a polygon is being drawn). Other
  // clicks pick a label as above
  void PickObjectOrLabelAt(LabelPickKind kind, const Vector3d &xSlice, bool objects = true);

  // This is set while the button that picked a label is down, so that moving
  // the mouse and letting go of the button don't paint or draw anything
  bool m_LabelPickInProgress = false;
};

#endif // SLICEWINDOWINTERACTIONDELEGATEWIDGET_H

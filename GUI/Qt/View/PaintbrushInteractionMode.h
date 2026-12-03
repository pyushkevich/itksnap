#ifndef PAINTBRUSHINTERACTIONMODE_H
#define PAINTBRUSHINTERACTIONMODE_H

#include <SliceWindowInteractionDelegateWidget.h>
#include <SNAPCommon.h>

class GenericSliceModel;
class PaintbrushModel;
class PaintbrushRenderer;

class PaintbrushInteractionMode : public SliceWindowInteractionDelegateWidget
{
  Q_OBJECT

public:
  PaintbrushInteractionMode(QWidget *parent, QWidget *canvasWidget);
  ~PaintbrushInteractionMode();

  irisGetMacro(Model, PaintbrushModel *)
  void SetModel(PaintbrushModel *m_Model);

  virtual void mousePressEvent(QMouseEvent *ev) override;
  virtual void mouseMoveEvent(QMouseEvent *ev) override;
  virtual void mouseReleaseEvent(QMouseEvent *ev) override;

  virtual void enterEvent(QEnterEvent *) override;
  virtual void leaveEvent(QEvent *) override;

  virtual void keyPressEvent(QKeyEvent *ev) override;
  virtual void keyReleaseEvent(QKeyEvent *ev) override;

public slots:

  virtual void onModelUpdate(const EventBucket &bucket) override;

protected:

  // Whether the modifiers are the pick modifier (Ctrl/Cmd) alone
  static bool IsPickModifier(Qt::KeyboardModifiers mods);

  // Show a pointing hand over an object a click of the AI brush would select
  void UpdateHoverCursor();

  PaintbrushModel *m_Model;
  bool m_HoverCursorShown = false;
};

#endif // PAINTBRUSHINTERACTIONMODE_H

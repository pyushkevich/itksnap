#ifndef SLICEINTERACTIONEVENTFILTER_H
#define SLICEINTERACTIONEVENTFILTER_H

#include <QObject>
#include <QPointer>
#include <QWidget>
#include "SNAPCommon.h"
#include "SliceInteractionCoordinator.h"

class QKeyEvent;
class QWheelEvent;

/**
  Passes the mouse, trackpad and key events of a slice view from Qt to the
  coordinator of its interaction modes. It is installed as an event filter on
  the widget that the slice is drawn on. All decisions about what the events
  mean are up to the modes.
  */
class SliceInteractionEventFilter : public QObject
{
  Q_OBJECT

public:
  explicit SliceInteractionEventFilter(QWidget *canvas);

  // Set the coordinator that gets the events
  void SetModel(SliceInteractionCoordinator *model) { m_Model = model; }

  // Set the widget that gets the wheel events that no mode uses.
  // This is the slider that goes through the slices
  void SetWheelEventTargetWidget(QWidget *w) { m_WheelEventTarget = w; }

  bool eventFilter(QObject *obj, QEvent *ev) override;

private:
  // Whether Qt sends us a leave event because the application is quitting
  bool IsWindowClosing() const { return !m_Canvas->window()->isVisible(); }

  // Pass an event to the coordinator. Returns true if it was used
  bool PassEvent(QEvent *ev);
  bool PassKeyEvent(QKeyEvent *ev);
  bool PassWheelEvent(QWheelEvent *ev);

  QWidget                              *m_Canvas;
  QPointer<QWidget>                     m_WheelEventTarget;
  SmartPtr<SliceInteractionCoordinator> m_Model;
};

#endif // SLICEINTERACTIONEVENTFILTER_H

#include "SliceInteractionEventFilter.h"
#include <QApplication>
#include <QGestureEvent>
#include <QKeyEvent>
#include <QMouseEvent>
#include <QPinchGesture>
#include <QWheelEvent>
#include <QWidget>

static int ConvertModifiers(Qt::KeyboardModifiers mods)
{
  // On the Mac, Qt already calls the Cmd key Ctrl, as we do
  int result = SlicePointerEvent::NO_MODIFIER;
  if (mods & Qt::ShiftModifier)
    result |= SlicePointerEvent::SHIFT;
  if (mods & Qt::ControlModifier)
    result |= SlicePointerEvent::CTRL;
  if (mods & Qt::AltModifier)
    result |= SlicePointerEvent::ALT;
  if (mods & Qt::MetaModifier)
    result |= SlicePointerEvent::META;
  return result;
}

static SlicePointerEvent::Button ConvertButton(Qt::MouseButton button)
{
  switch (button)
  {
    case Qt::LeftButton: return SlicePointerEvent::LEFT;
    case Qt::RightButton: return SlicePointerEvent::RIGHT;
    case Qt::MiddleButton: return SlicePointerEvent::MIDDLE;
    default: return SlicePointerEvent::NO_BUTTON;
  }
}

SliceInteractionEventFilter::SliceInteractionEventFilter(QWidget *canvas)
  : QObject(canvas)
  , m_Canvas(canvas)
{}

bool SliceInteractionEventFilter::eventFilter(QObject *obj, QEvent *ev)
{
  if (!m_Model)
    return QObject::eventFilter(obj, ev);

  switch (ev->type())
  {
    case QEvent::MouseButtonPress:
    case QEvent::MouseButtonRelease:
    case QEvent::MouseButtonDblClick:
    case QEvent::MouseMove:
    case QEvent::Enter:
    case QEvent::Leave:
    case QEvent::Wheel:
    case QEvent::Gesture:
    case QEvent::KeyPress:
    {
      bool used = this->PassEvent(ev);
      ev->setAccepted(used);
      return used;
    }
    default:
      return QObject::eventFilter(obj, ev);
  }
}

bool SliceInteractionEventFilter::PassEvent(QEvent *ev)
{
  SlicePointerEvent out;
  switch (ev->type())
  {
    case QEvent::KeyPress:
      return this->PassKeyEvent(static_cast<QKeyEvent *>(ev));

    case QEvent::Wheel:
      return this->PassWheelEvent(static_cast<QWheelEvent *>(ev));

    case QEvent::Enter:
      // The slice view under the mouse has the keyboard focus, and it gets the
      // moves of the mouse also when no button is down
      m_Canvas->setFocus();
      m_Canvas->setMouseTracking(true);
      out.type = SlicePointerEvent::ENTER;
      break;

    case QEvent::Leave:
      m_Canvas->clearFocus();
      m_Canvas->setMouseTracking(false);
      out.type = SlicePointerEvent::LEAVE;
      break;

    case QEvent::Gesture:
    {
      auto *pinch = static_cast<QPinchGesture *>(static_cast<QGestureEvent *>(ev)->gesture(Qt::PinchGesture));
      if (!pinch)
        return false;

      if (pinch->state() == Qt::GestureStarted)
        out.type = SlicePointerEvent::PINCH_BEGIN;
      else if (pinch->state() == Qt::GestureUpdated)
        out.type = SlicePointerEvent::PINCH_UPDATE;
      else if (pinch->state() == Qt::GestureFinished)
        out.type = SlicePointerEvent::PINCH_END;
      else
        return true;
      out.pinch_scale = pinch->totalScaleFactor();
      break;
    }

    default:
    {
      auto *mouse = static_cast<QMouseEvent *>(ev);
      out.type = ev->type() == QEvent::MouseButtonPress     ? SlicePointerEvent::PRESS
                 : ev->type() == QEvent::MouseButtonRelease ? SlicePointerEvent::RELEASE
                 : ev->type() == QEvent::MouseButtonDblClick
                   ? SlicePointerEvent::DOUBLE_CLICK
                   : SlicePointerEvent::MOVE;
      out.position = Vector2d(mouse->position().x(), mouse->position().y());
      out.button = ConvertButton(mouse->button());
      out.modifiers = ConvertModifiers(mouse->modifiers());
    }
  }
  return m_Model->ProcessEvent(out);
}

bool SliceInteractionEventFilter::PassKeyEvent(QKeyEvent *ev)
{
  SliceKeyEvent::Key key;
  switch (ev->key())
  {
    case Qt::Key_Up: key = SliceKeyEvent::KEY_UP; break;
    case Qt::Key_Down: key = SliceKeyEvent::KEY_DOWN; break;
    case Qt::Key_Left: key = SliceKeyEvent::KEY_LEFT; break;
    case Qt::Key_Right: key = SliceKeyEvent::KEY_RIGHT; break;
    case Qt::Key_PageUp: key = SliceKeyEvent::KEY_PAGE_UP; break;
    case Qt::Key_PageDown: key = SliceKeyEvent::KEY_PAGE_DOWN; break;
    default: return false;
  }
  return m_Model->ProcessKeyEvent(SliceKeyEvent(key, ConvertModifiers(ev->modifiers())));
}

bool SliceInteractionEventFilter::PassWheelEvent(QWheelEvent *ev)
{
  SlicePointerEvent out(SlicePointerEvent::WHEEL, Vector2d(ev->position().x(), ev->position().y()),
                        SlicePointerEvent::NO_BUTTON, ConvertModifiers(ev->modifiers()));
  out.wheel = Vector2d(ev->angleDelta().x(), ev->angleDelta().y());
  if (m_Model->ProcessEvent(out))
    return true;

  // Shift and the wheel is for components and time points. When there are none
  // it does nothing
  if (!m_WheelEventTarget || out.modifiers == SlicePointerEvent::SHIFT)
    return false;

  // We want to scroll 1 line at a time!
  int scrollLines = QApplication::wheelScrollLines();
  QApplication::setWheelScrollLines(1);
  QWheelEvent copy(ev->position(), ev->globalPosition(), ev->pixelDelta(), ev->angleDelta(),
                   ev->buttons(), ev->modifiers(), ev->phase(), ev->inverted());
  QCoreApplication::sendEvent(m_WheelEventTarget, &copy);
  QApplication::setWheelScrollLines(scrollLines);
  return true;
}

#ifndef SLICEPOINTEREVENT_H
#define SLICEPOINTEREVENT_H

#include "IRISVectorTypes.h"

/**
  Something that the user did with the mouse or the trackpad in a slice view.
  The view makes these from the events of its toolkit (Qt, or the browser) and
  passes them to the interaction models, which decide what they mean.
  */
struct SlicePointerEvent
{
  enum Type
  {
    PRESS,
    RELEASE,
    DOUBLE_PRESS,   // The second press of a double click. Windows headers have a
                    // macro called DOUBLE_CLICK, so we can't use that name
    MOVE,           // With or without buttons down
    ENTER,          // The pointer enters or leaves the view
    LEAVE,
    WHEEL,
    PINCH_BEGIN,    // Zooming with two fingers
    PINCH_UPDATE,
    PINCH_END
  };

  enum Button
  {
    NO_BUTTON = 0,
    LEFT = 1,
    RIGHT = 2,
    MIDDLE = 4
  };

  enum Modifier
  {
    NO_MODIFIER = 0,
    SHIFT = 1,
    CTRL = 2,       // Ctrl, or Cmd on the Mac
    ALT = 4,        // Alt, or Option on the Mac
    META = 8        // The Windows key, or Ctrl on the Mac
  };

  SlicePointerEvent() {}
  SlicePointerEvent(Type type, const Vector2d &position,
                    Button button = NO_BUTTON, int modifiers = NO_MODIFIER)
    : type(type), position(position), button(button), modifiers(modifiers) {}

  Type type = MOVE;

  // Where the pointer is, in logical pixels (i.e., not multiplied by the pixel
  // ratio of the display) from the top left corner of the slice view, with y
  // pointing down. This is what both Qt and the browser give us
  Vector2d position = Vector2d(0.0);

  // The button that was pressed or released
  Button button = NO_BUTTON;

  // All the buttons that are down, a combination of Button values, or -1 if the
  // view can't tell. We don't always get the release of a button, e.g., when
  // the press opens a menu. With this, a drag does not go on after that
  int buttons_down = -1;

  // The modifier keys that are down, a combination of Modifier values
  int modifiers = NO_MODIFIER;

  // How far the wheel turned, 120 for each notch of a regular mouse wheel
  Vector2d wheel = Vector2d(0.0);

  // The zoom factor of a pinch since it began
  double pinch_scale = 1.0;
};

/**
  A key that was pressed while a slice view has the keyboard focus. Only the
  keys that the interaction models use are here. The view keeps the others.
  */
struct SliceKeyEvent
{
  enum Key
  {
    KEY_UP,
    KEY_DOWN,
    KEY_LEFT,
    KEY_RIGHT,
    KEY_PAGE_UP,
    KEY_PAGE_DOWN,
    KEY_SPACE,
    KEY_ESCAPE
  };

  SliceKeyEvent(Key key, int modifiers = SlicePointerEvent::NO_MODIFIER)
    : key(key), modifiers(modifiers) {}

  Key key;

  // A combination of SlicePointerEvent::Modifier values
  int modifiers;
};

#endif // SLICEPOINTEREVENT_H

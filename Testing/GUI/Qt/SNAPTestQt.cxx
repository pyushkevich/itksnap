#include "SNAPTestQt.h"
#include "MainImageWindow.h"

#include <QAction>
#include <QLineEdit>
#include <QFile>
#include <QToolButton>
#include <QMenu>
#include <QPointer>
#include <QTextStream>
#include <QDebug>
#include <QPushButton>
#include <QTimer>
#include <QThread>
#include <QApplication>
#include <QAbstractItemView>
#include <QComboBox>
#include <QMouseEvent>
#include <QWheelEvent>
#include <QApplication>
#include <QKeySequence>
#include <QDir>
#include <QDateTime>
#include <SNAPQApplication.h>
#include <QDeadlineTimer>
#include <QMetaMethod>
#include <QPixmap>


#include "SNAPQtCommon.h"

#if QT_VERSION >= 0x050000
  #include <QJSEngine>
#else
  #include <QScriptEngine>
  #define QJSEngine QScriptEngine
  #define QJSValue QScriptValue
#endif

using namespace std;

SNAPTestQt::SNAPTestQt(MainImageWindow *win,
    std::string datadir, double accel_factor)
: m_Acceleration(accel_factor), m_Parent(win)
{
  // We need a dummy parent to prevent self-deletion
  m_DummyParent = new QObject();
  this->setParent(m_DummyParent);

  // Create the script engine
  m_ScriptEngine = new QJSEngine();

  // Assign the window as a variable in the script engine
  QJSValue mwin = m_ScriptEngine->newQObject(win);
  m_ScriptEngine->globalObject().setProperty("mainwin", mwin);

  // Provide a pointer to the engine
  QJSValue vthis = m_ScriptEngine->newQObject(this);
  m_ScriptEngine->globalObject().setProperty("engine", vthis);

  QJSValue test = m_ScriptEngine->newQObject(win->findChild<QPushButton *>("btnLoadMain"));
  m_ScriptEngine->globalObject().setProperty("btn", test);

  // Assign the data directory to the script engine
  m_ScriptEngine->globalObject().setProperty("datadir", from_utf8(datadir));

  // A writable directory for files that tests save (the data directory may
  // be read-only, e.g. a source checkout)
  m_ScriptEngine->globalObject().setProperty("tempdir", QDir::tempPath());
}

SNAPTestQt::~SNAPTestQt()
{
  delete m_ScriptEngine;
  setParent(NULL);
  delete m_DummyParent;
}

#include <QFileInfo>

void
SNAPTestQt::LaunchTest(std::string test)
{
  // Special case: listing all tests
  if(test == "list")
    {
    ListTests();
    application_exit(SUCCESS);
    }

  // Create and run the thread
  m_Worker = new TestWorker(this, from_utf8(test), m_ScriptEngine, m_Acceleration);

  connect(m_Worker, SIGNAL(finished()), m_Worker, SLOT(deleteLater()));

  m_Worker->start();
}

// The script runs on a worker thread, but widgets and item models may only
// be accessed on the GUI thread (while the GUI thread changes the widget
// tree, a lookup from the worker thread can crash). Run f on the GUI thread
// and wait for its result.
template <class F>
static auto RunOnGuiThread(F f) -> decltype(f())
{
  if(QThread::currentThread() == qApp->thread())
    return f();

  decltype(f()) result{};
  QMetaObject::invokeMethod(qApp, [&]() { result = f(); }, Qt::BlockingQueuedConnection);
  return result;
}

// Engine calls on a null object (e.g., a widget that was not found because
// its name is misspelled or a dialog did not open) fail the test with a
// script error, instead of crashing the application
bool SNAPTestQt::checkObject(QObject *obj, QString what)
{
  if(obj)
    return true;

  m_ScriptEngine->throwError(QJSValue::ReferenceError, what);
  return false;
}

QObject *SNAPTestQt::findRequiredChild(QObject *parent, QString child)
{
  if(!checkObject(parent, QString("Parent of child %1 is null").arg(child)))
    return nullptr;

  QObject *obj = RunOnGuiThread([&]() { return parent->findChild<QObject *>(child); });
  checkObject(obj, QString("Child %1 not found").arg(child));
  return obj;
}

QObject *SNAPTestQt::findChild(QObject *parent, QString child)
{
  if(!checkObject(parent, QString("findChild(%1) called on a null parent").arg(child)))
    return nullptr;

  return RunOnGuiThread([&]() { return parent->findChild<QObject *>(child); });
}

QObject *SNAPTestQt::findVisibleChild(QObject *parent, QString child)
{
  if(!checkObject(parent, QString("findVisibleChild(%1) called on a null parent").arg(child)))
    return nullptr;

  return RunOnGuiThread([&]() -> QObject * {
    foreach(QWidget *w, parent->findChildren<QWidget *>(child))
      if(w->isVisible())
        return w;
    return nullptr;
  });
}

QWidget *SNAPTestQt::findWidget(QString widgetName)
{
  return RunOnGuiThread([&]() -> QWidget * {
    foreach(QWidget *w, QApplication::allWidgets())
      if(w->objectName() == widgetName)
        return w;
    return nullptr;
  });
}


QVariant SNAPTestQt::tableItemText(QObject *table, int row, int col)
{
  return RunOnGuiThread([&]() -> QVariant {
    QAbstractItemView *view = dynamic_cast<QAbstractItemView *>(table);
    if(view)
      {
      QAbstractItemModel *model = view->model();
      return model->data(model->index(row, col));
      }
    return QVariant();
  });
}


QVariant SNAPTestQt::itemData(QObject *view, int row, int col, int role)
{
  return RunOnGuiThread([&]() -> QVariant {
    QAbstractItemView *v = dynamic_cast<QAbstractItemView *>(view);
    if(v)
      {
      QAbstractItemModel *model = v->model();
      return model->data(model->index(row, col), role);
      }
    return QVariant();
  });
}

int SNAPTestQt::itemCount(QObject *view)
{
  return RunOnGuiThread([&]() -> int {
    QAbstractItemView *v = dynamic_cast<QAbstractItemView *>(view);
    return v ? v->model()->rowCount() : -1;
  });
}

QVariantList SNAPTestQt::menuActions(QObject *menuOrButton)
{
  return RunOnGuiThread([&]() -> QVariantList {
    QMenu *menu = qobject_cast<QMenu *>(menuOrButton);
    if(QToolButton *tb = qobject_cast<QToolButton *>(menuOrButton))
      menu = tb->menu();
    else if(QPushButton *pb = qobject_cast<QPushButton *>(menuOrButton))
      menu = pb->menu();

    QVariantList list;
    if(menu)
      {
      for(QAction *action : menu->actions())
        {
        if(action->isSeparator())
          continue;
        QVariantMap item;
        item["text"] = action->text();
        item["data"] = action->data();
        item["enabled"] = action->isEnabled();
        list.append(item);
        }
      }
    return list;
  });
}

void SNAPTestQt::clickItem(QObject *view, int row, int col)
{
  QAbstractItemView *v = dynamic_cast<QAbstractItemView *>(view);
  if(!v)
    {
    testFailed("clickItem called on an object that is not an item view");
    return;
    }
  QPointer<QAbstractItemView> pv(v);
  QMetaObject::invokeMethod(v, [pv, row, col]() {
    if(pv)
      emit pv->clicked(pv->model()->index(row, col));
    }, Qt::QueuedConnection);
}


QModelIndex SNAPTestQt::findItem(QObject *container, QVariant text)
{
  return RunOnGuiThread([&]() -> QModelIndex {
    QAbstractItemModel *model = NULL;

    // Is it a combo box?
    if(QComboBox *combo = dynamic_cast<QComboBox *>(container))
      model = combo->model();

    // Is it an item view?
    else if(QAbstractItemView *itemview = dynamic_cast<QAbstractItemView *>(container))
      model = itemview->model();

    // Find the item
    if(model)
      {
      QModelIndexList found = model->match(model->index(0,0),Qt::DisplayRole,text);
      if(found.size())
        return found.at(0);
      }

    return QModelIndex();
  });
}

void SNAPTestQt::invoke(QObject *object, QString slot)
{
  if(!object)
    m_ScriptEngine->throwError(QJSValue::ReferenceError,
                               QString("Invoked slot %1 on null object").arg(slot));
  else
    QMetaObject::invokeMethod(object, slot.toStdString().c_str(), Qt::QueuedConnection);
}

void SNAPTestQt::trigger(QString action_name, QObject *parent)
{
  auto *action = dynamic_cast<QAction *>(findChild(parent ? parent : this->m_Parent, action_name));
  invoke(action, "trigger");
}

void SNAPTestQt::comboBoxSelect(QObject *widget, QString itemText)
{
  auto *combo = dynamic_cast<QComboBox *>(widget);
  if(!combo)
    {
    m_ScriptEngine->throwError(QJSValue::ReferenceError,
                               QString("comboBoxSelect target not a combo box"));
    return;
    }

  int row = findItemRow(widget, itemText).toInt();
  setProperty(widget, "currentIndex", row);
}

// Property get/set block until the GUI thread has run them, so the script
// sees the result (and anything it triggers) immediately after
QVariant SNAPTestQt::getProperty(QObject *obj, QString name)
{
  QVariant result;
  if(!checkObject(obj, QString("getProperty(%1) called on a null object").arg(name)))
    return result;

  QByteArray prop = name.toUtf8();
  QMetaObject::invokeMethod(obj, [obj, prop, &result]() {
      result = obj->property(prop.constData());
    }, Qt::BlockingQueuedConnection);
  return result;
}

void SNAPTestQt::setProperty(QObject *obj, QString name, QVariant value)
{
  if(!checkObject(obj, QString("setProperty(%1) called on a null object").arg(name)))
    return;

  QByteArray prop = name.toUtf8();
  QMetaObject::invokeMethod(obj, [obj, prop, value]() {
      obj->setProperty(prop.constData(), value);
    }, Qt::BlockingQueuedConnection);
}

// Default is non-blocking (a method call could open a nested modal dialog,
// which would deadlock a blocking connection) -- pass block=true only for
// calls you know don't do that, to replace a guessed sleep() with a real
// synchronization point. Resolved via QMetaMethod so any argument type/count
// the target actually declares works, not just a hardcoded set.
void SNAPTestQt::callMethod(QObject *obj, QString method, QVariantList args, bool block)
{
  if(!checkObject(obj, QString("Method %1 called on a null object").arg(method)))
    return;

  Qt::ConnectionType ct = block ? Qt::BlockingQueuedConnection : Qt::QueuedConnection;
  const QMetaObject *mo = obj->metaObject();
  QByteArray name = method.toUtf8();

  for(int i = 0; i < mo->methodCount(); i++)
    {
    QMetaMethod mm = mo->method(i);
    if(mm.name() != name || mm.parameterCount() != args.size())
      continue;

    QVariant converted[5];
    QGenericArgument ga[5];
    for(int j = 0; j < args.size(); j++)
      {
      converted[j] = args[j];
      converted[j].convert(QMetaType(mm.parameterType(j)));
      ga[j] = QGenericArgument(mm.parameterTypeName(j), converted[j].data());
      }

    mm.invoke(obj, ct, ga[0], ga[1], ga[2], ga[3], ga[4]);
    return;
    }

  m_ScriptEngine->throwError(QJSValue::ReferenceError,
                             QString("No method %1/%2 found").arg(method).arg(args.size()));
}

QVariant SNAPTestQt::getChildProperty(QObject *parent, QString childName, QString propName)
{
  QObject *child = findRequiredChild(parent, childName);
  if(!child)
    return QVariant();
  return getProperty(child, propName);
}

void SNAPTestQt::setChildProperty(QObject *parent, QString childName, QString propName, QVariant value)
{
  QObject *child = findRequiredChild(parent, childName);
  if(!child)
    return;
  setProperty(child, propName, value);
}

void SNAPTestQt::callChildMethod(QObject *parent, QString childName, QString method, QVariantList args, bool block)
{
  QObject *child = findRequiredChild(parent, childName);
  if(!child)
    return;
  callMethod(child, method, args, block);
}

void SNAPTestQt::click(QObject *obj, bool block)
{
  callMethod(obj, "click", QVariantList(), block);
}

void SNAPTestQt::clickChild(QObject *parent, QString childName, bool block)
{
  QObject *child = findRequiredChild(parent, childName);
  if(!child)
    return;
  click(child, block);
}

void SNAPTestQt::toggle(QObject *obj, bool block)
{
  callMethod(obj, "toggle", QVariantList(), block);
}

void SNAPTestQt::close(QObject *obj, bool block)
{
  callMethod(obj, "close", QVariantList(), block);
}

void SNAPTestQt::closeChild(QObject *parent, QString childName, bool block)
{
  QObject *child = findRequiredChild(parent, childName);
  if(!child)
    return;
  close(child, block);
}

void SNAPTestQt::validateProperty(QObject *obj, QString name, QVariant expected, double precision)
{
  validateValue(getProperty(obj, name), expected, precision);
}

void SNAPTestQt::validateChildProperty(QObject *parent, QString childName, QString propName,
                                        QVariant expected, double precision)
{
  QObject *child = findRequiredChild(parent, childName);
  if(!child)
    return;
  validateValue(getProperty(child, propName), expected, precision);
}


QVariant SNAPTestQt::findItemRow(QObject *container, QVariant text)
{
  QModelIndex idx = findItem(container, text);
  if(idx.isValid())
    return idx.row();

  return QVariant();
}

QVariant SNAPTestQt::findItemColumn(QObject *container, QVariant text)
{
  QModelIndex idx = findItem(container, text);
  if(idx.isValid())
    return idx.column();

  return QVariant();
}


QString SNAPTestQt::screenshot(QString filename)
{
  return screenshotInternal(filename, nullptr, false);
}

QString SNAPTestQt::screenshot(QString filename, QObject *widget)
{
  return screenshotInternal(filename, widget, true);
}

QString SNAPTestQt::screenshotInternal(QString filename, QObject *target, bool explicit_target)
{
  QString path = QFileInfo(filename).absoluteFilePath();
  QString error;

  // Widgets may only be touched on the GUI thread; the script runs on a worker
  QMetaObject::invokeMethod(m_Parent, [&]() {
      QWidget *w = nullptr;
      if(explicit_target)
        {
        w = qobject_cast<QWidget *>(target);
        if(!w)
          {
          error = QString("screenshot target is %1").arg(target ? "not a widget" : "null");
          return;
          }
        }
      else
        {
        w = QApplication::activeModalWidget();
        if(!w)
          w = QApplication::activeWindow();
        if(!w)
          w = m_Parent;
        }

      if(!w->isVisible())
        {
        error = QString("screenshot target %1 is not visible").arg(w->objectName());
        return;
        }

      // grab() renders the widget (OpenGL/VTK children included) offscreen,
      // so overlapping windows and screen capture permissions do not matter
      QDir().mkpath(QFileInfo(path).absolutePath());
      if(!w->grab().save(path))
        error = QString("unable to save screenshot to %1").arg(path);
    }, Qt::BlockingQueuedConnection);

  if(error.size())
    {
    qWarning() << error;
    m_ScriptEngine->throwError(QJSValue::GenericError, error);
    return QString();
    }

  return path;
}

void SNAPTestQt::print(QString text)
{
  qDebug() << text;
}

QString SNAPTestQt::getEnv(QString name)
{
  return qEnvironmentVariable(name.toUtf8().constData());
}

double SNAPTestQt::fileModifiedTime(QString filename)
{
  QFileInfo fi(filename);
  return fi.exists() ? (double) fi.lastModified().toMSecsSinceEpoch() : -1.0;
}

bool SNAPTestQt::copyFile(QString source, QString target)
{
  if(QFileInfo::exists(target))
    QFile::remove(target);
  return QFile::copy(source, target);
}

bool SNAPTestQt::removeFile(QString filename)
{
  return QFile::remove(filename);
}

void SNAPTestQt::printChildrenRecursive(QObject *parent, QString offset, const char *className)
{
  if(parent)
    {
    if(!className || parent->inherits(className))
      {
      QString line = QString("%1%2 : %3").arg(offset,parent->metaObject()->className(),parent->objectName());
      qDebug() << line;
      }

    foreach (QObject* child, parent->children())
      {
      QWidget *widget = dynamic_cast<QWidget *>(child);
      if(widget)
        printChildrenRecursive(child, offset + "  ", className);
      }
    }
  else
    {
    qDebug() << "NULL passed to printChild";
    }
}

void SNAPTestQt::printChildren(QObject *parent)
{
  printChildrenRecursive(parent, "");
}

void SNAPTestQt::printChildren(QObject *parent, QString className)
{
  const char *cn = NULL;
  if(!className.isNull())
    {
    QByteArray ba = className.toLocal8Bit();
    cn = ba.data();
    }
  printChildrenRecursive(parent, "", cn);
}

void SNAPTestQt::validateValue(QVariant v1, QVariant v2, double precision)
{
  // precision < 0 means exact comparison; otherwise numeric within tolerance
  bool failed;
  QString msg;
  if(precision >= 0)
    {
    failed = fabs(v1.toDouble() - v2.toDouble()) > precision;
    msg = QString("Validation %1 == %2 (with precision %3) %4!")
        .arg(v1.toDouble()).arg(v2.toDouble()).arg(precision).arg(failed ? "failed" : "ok");
    }
  else
    {
    failed = v1 != v2;
    msg = QString("Validation %1 == %2 %3!").arg(v1.toString(), v2.toString(), failed ? "failed" : "ok");
    }

  if(failed)
    {
    qWarning() << msg;
    m_ScriptEngine->throwError(QJSValue::GenericError, msg);
    }
  else
    {
    qDebug() << msg;
    }
}

void SNAPTestQt::application_exit(int rc)
{
  QMetaObject::invokeMethod(
        QCoreApplication::instance(), "quitWithReturnCode", Qt::QueuedConnection,
        Q_ARG(int, rc));
}

void SNAPTestQt::postKeyEventInternal(QObject *object, QString key)
{
    QWidget *widget = dynamic_cast<QWidget *>(object);
    if(widget)
    {
        QKeySequence seq(key);
        if(seq.count() == 1)
        {
            QKeyCombination code = seq[0];
            Qt::Key key = code.key();
            Qt::KeyboardModifiers mods = code.keyboardModifiers();

            QKeyEvent *ev = new QKeyEvent(QEvent::KeyPress, key, mods);
            QApplication::postEvent(widget, ev);
        }
    }
}

void SNAPTestQt::sleep(int milli_sec)
{
  // Scale requested sleep time by acceleration factor
  int ms_actual = (int)(milli_sec / m_Acceleration);

  // Sleep
  TestWorker::sleep_ms(ms_actual);
}

void SNAPTestQt::testFailed(QString reason)
{
  qWarning() << reason;
  m_ScriptEngine->throwError(QJSValue::GenericError, reason);
  // application_exit(REGRESSION_TEST_FAILURE);
}


// The mouse and wheel events are created on the GUI thread, not only handled
// there: their constructors change the state of the mouse that Qt shares between
// all events (QPointingDevice), so creating them on the script's thread while the
// GUI thread uses another event can corrupt the memory
void SNAPTestQt::postMouseEvent(QObject *object, double rel_x, double rel_y, QString eventType, QString button)
{
  if(!checkObject(object, QString("postMouseEvent called on a null object")))
    return;

  // Special case handlers
  if(eventType == "click")
    {
    postMouseEvent(object, rel_x, rel_y, "press", button);
    postMouseEvent(object, rel_x, rel_y, "release", button);
    return;
    }

  QWidget *widget = dynamic_cast<QWidget *>(object);
  if(!widget)
    return;

  RunOnGuiThread([&]() {
    QSize size = widget->size();
    QPointF localPos((int)(size.width() * rel_x), (int)(size.height() * rel_y));
    QPointF globalPos = widget->mapToGlobal(localPos); // added global pos to fix deprected QMouseEvent Constructor issue

    // The button may come with modifiers, like "ctrl+shift+left"
    Qt::MouseButton btn = Qt::NoButton;
    Qt::KeyboardModifiers mods = Qt::NoModifier;
    for(const QString &part : button.toLower().split("+"))
      {
      if(part == "left")
        btn = Qt::LeftButton;
      else if(part == "right")
        btn = Qt::RightButton;
      else if(part == "middle")
        btn = Qt::MiddleButton;
      else if(part == "ctrl")
        mods |= Qt::ControlModifier;
      else if(part == "shift")
        mods |= Qt::ShiftModifier;
      else if(part == "alt")
        mods |= Qt::AltModifier;
      }

    // The mouse entering the widget is an event of its own. The slice views
    // only follow the mouse without a button after they get one
    if(eventType == "enter")
      {
      QApplication::postEvent(widget, new QEnterEvent(localPos, localPos, globalPos));
      return true;
      }

    QEvent::Type type = QEvent::None;
    if(eventType == "press")
      type = QEvent::MouseButtonPress;
    else if(eventType == "release")
      type = QEvent::MouseButtonRelease;
    else if(eventType == "move")
      type = QEvent::MouseMove;

    // A move event has no button of its own, only the button held down
    Qt::MouseButton evbtn = (type == QEvent::MouseMove) ? Qt::NoButton : btn;
    QMouseEvent *event = new QMouseEvent(type, localPos, globalPos, evbtn, btn, mods);
    QApplication::postEvent(widget, event);
    return true;
  });
}

void SNAPTestQt::postWheelEvent(QObject *object, double rel_x, double rel_y, int steps, QString modifiers)
{
  if(!checkObject(object, QString("postWheelEvent called on a null object")))
    return;

  QWidget *widget = dynamic_cast<QWidget *>(object);
  if(!widget)
    return;

  RunOnGuiThread([&]() {
    QSize size = widget->size();
    QPointF localPos((int)(size.width() * rel_x), (int)(size.height() * rel_y));
    QPointF globalPos = widget->mapToGlobal(localPos);

    Qt::KeyboardModifiers mods = Qt::NoModifier;
    if(modifiers.contains("ctrl"))
      mods |= Qt::ControlModifier;
    if(modifiers.contains("shift"))
      mods |= Qt::ShiftModifier;
    if(modifiers.contains("alt"))
      mods |= Qt::AltModifier;

    // One notch of a mouse wheel is 120 units
    QApplication::postEvent(widget, new QWheelEvent(
      localPos, globalPos, QPoint(), QPoint(0, 120 * steps), Qt::NoButton, mods, Qt::NoScrollPhase, false));
    return true;
  });
}

QObject *SNAPTestQt::activeDialog()
{
  for(int i = 0; i < 20; i++)
    {
    QObject *dialog = RunOnGuiThread([]() -> QObject * { return QApplication::activeModalWidget(); });
    if(dialog)
      return dialog;
    QThread::msleep(50);
    }
  return nullptr;
}

void SNAPTestQt::typeText(QObject *dialog, QString text)
{
  if(!checkObject(dialog, QString("typeText called on a null dialog")))
    return;

  bool found = RunOnGuiThread([&]() {
    QLineEdit *edit = dialog->findChild<QLineEdit *>();
    if(edit)
      {
      edit->selectAll();
      edit->insert(text);
      }
    return edit != nullptr;
  });
  if(!found)
    testFailed("typeText found no line edit");
}

void SNAPTestQt::postKeyEvent(QObject *object, QString key)
{
  if(!checkObject(object, QString("postKeyEvent(%1) called on a null object").arg(key)))
    return;

  // We need the code to run in the main thread
  QMetaObject::invokeMethod(
    this, "postKeyEventInternal", Qt::QueuedConnection, Q_ARG(QObject *, object), Q_ARG(QString, key));
}


SNAPTestQt::ReturnCode
SNAPTestQt::ListTests()
{
  QDir script_dir(":/scripts/Scripts");
  QStringList filters; filters << "test_*.js";
  script_dir.setNameFilters(filters);
  QStringList files = script_dir.entryList();

  QRegularExpression rx("test_(.*).js");

  cout << "Available Tests" << endl;
  foreach(const QString &test, files)
    {
    auto rm = rx.match(test);
    if(rm.hasMatch())
      cout << "  " << rm.captured(1).toStdString() << endl;
    }

  return SUCCESS;
}


TestWorker::TestWorker(QObject *parent, QString script, QJSEngine *engine, double accel_factor)
  : QThread(parent)
{
  m_MainScript = script;
  m_Engine = engine;
  m_Acceleration = accel_factor > 0.0 ? accel_factor : 1.0;
}

void TestWorker::run()
{
  // Add ourselves to the engine
  QJSValue mwin = m_Engine->newQObject(this);
  m_Engine->globalObject().setProperty("thread", mwin);

  // Make sure full output is captured
  qDebug() << "CTEST_FULL_OUTPUT";

  // Run the top-level script
  source(m_MainScript);
}

void TestWorker::sleep_ms(unsigned int msec)
{
  QThread::msleep(msec);
}

void TestWorker::wait(unsigned int msec)
{
  msleep(msec);
}

bool TestWorker::readScript(QString script_url, QString &script)
{
  // Find the script file corresponding to the test. A missing script must fail
  // the test: otherwise a test whose script is misnamed or not in
  // TestingScripts.qrc runs nothing and passes.
  QFile file(script_url);
  if(!file.open(QIODevice::ReadOnly))
    {
    qWarning() << QString("Unable to read test script %1").arg(script_url);
    return false;
    }

  // Read the script
  QTextStream stream(&file);

  // Read the script line by line, making substitutions
  while(!stream.atEnd())
    {
    QString line = stream.readLine();
    auto rmSleep = QRegularExpression("^\\s*$").match(line);
    auto rmComment = QRegularExpression("//===\\s+(\\w+.*)").match(line);
    // QRegExp rxInclude("include.*\\((\\w+.*)\\)");
    auto rmInclude = QRegularExpression("include.*\"(\\w+.*)\".*").match(line);

    if(rmSleep.hasMatch())
      {
      line = QString("engine.sleep(500)");
      }
    else if(rmComment.hasMatch())
      {
      line = QString("engine.print(\"%1\")").arg(rmComment.captured(1));
      }
    else if(rmInclude.hasMatch())
      {
      QString child_url = rmInclude.captured(1);
      if(!QFileInfo(child_url).isReadable())
        child_url = QString(":/scripts/Scripts/test_%1.js").arg(child_url);

      qDebug() << "Including : " << child_url;

      if(!this->readScript(child_url, script))
        return false;
      line = "";
      }

    script += line;
    script += "\n";
    }

  // Close the file
  file.close();
  return true;
}

void TestWorker::source(QString script_url)
{
  // The test may be a path to an actual file
  if(!QFileInfo(script_url).isReadable())
    script_url = QString(":/scripts/Scripts/test_%1.js").arg(script_url);

  // Report which test we are accessing
  qDebug() << "Running test: " << script_url;

  QString script;
  if(!this->readScript(script_url, script))
    {
    SNAPTestQt::application_exit(SNAPTestQt::NO_SUCH_TEST);
    return;
    }

  // Execute it
  QJSValue rc = m_Engine->evaluate(script);
  qWarning() << "Return code from evaluate is " << rc.toString();
  if(rc.isError())
    {
    qWarning() << "JavaScript exception:" << rc.toString();
    SNAPTestQt::application_exit(SNAPTestQt::EXCEPTION_CAUGHT);
    }
  else
    {
    qDebug() << "Successfully completed test script with return code " << rc.toString();
    SNAPTestQt::application_exit(SNAPTestQt::SUCCESS);
    }
}

#include "ProgressReportWidget.h"

#include "ProgressReportWidget.h"
#include <QLabel>
#include <QPropertyAnimation>
#include <QGraphicsOpacityEffect>
#include <QProgressBar>
#include <QPushButton>
#include <QHBoxLayout>
#include <QVBoxLayout>
#include <QPainter>
#include <QTimer>
#include <QEvent>
#include <QResizeEvent>
#include <QVBoxLayout>
#include <QApplication>
#include <QDateTime>

// === ProgressReportWidget =====================================

ProgressReportWidget::ProgressReportWidget(QWidget *parent, bool floating)
  : QWidget(parent), m_floating(floating)
{
  if (m_floating)
  {
    setWindowFlags(Qt::FramelessWindowHint | Qt::Tool);
    setAttribute(Qt::WA_TransparentForMouseEvents, false);
    parent->installEventFilter(this);
  }

  setStyleSheet(R"(
    ProgressReportWidget {
        background-color: rgba(30,30,30,180);
        border-radius: 8px;
    }

    QLabel {
        color : rgba(255,255,255,180);
    }

)");

  m_layout = new QVBoxLayout(this);
  m_layout->setContentsMargins(6, 6, 6, 6);
  m_layout->setSpacing(6);
  m_layout->setSizeConstraint(QLayout::SetMinAndMaxSize);

  if (m_floating)
  {
    setVisible(false);

    auto *eff = new QGraphicsOpacityEffect(this);
    eff->setEnabled(false);
    setGraphicsEffect(eff);

    m_fadeInAnimation = new QPropertyAnimation(eff, "opacity");
    // m_fadeInAnimation->setDuration(250);
    m_fadeInAnimation->setDuration(0);
    m_fadeInAnimation->setStartValue(0.0);
    m_fadeInAnimation->setEndValue(1.0);

    m_fadeOutAnimation = new QPropertyAnimation(eff, "opacity");
    m_fadeOutAnimation->setDuration(250);
    m_fadeOutAnimation->setStartValue(1.0);
    m_fadeOutAnimation->setEndValue(0.0);

    connect(m_fadeInAnimation, &QPropertyAnimation::finished, this,
            [this](){ this->graphicsEffect()->setEnabled(false); });
    connect(m_fadeOutAnimation, &QPropertyAnimation::finished, this,
            [this] { setVisible(false); });
  }
}

void
ProgressReportWidget::repositionToParent()
{
  if (auto *p = parentWidget())
  {
    QPoint pos = p->rect().bottomRight();
    pos.setX(pos.x() - width() - 32);
    pos.setY(pos.y() - height() - 48);
    move(p->mapToGlobal(pos));
  }
}


void
ProgressReportWidget::setAutoRemoveSecs(int secs)
{
  m_autoRemoveSecs = secs;
}
void
ProgressReportWidget::setSpinnerDelayMs(int ms)
{
  m_spinnerDelayMs = ms;
}

bool
ProgressReportWidget::event(QEvent *event)
{
  if (m_floating && event->type() == QEvent::Resize)
    repositionToParent();
  return QWidget::event(event);
}

bool
ProgressReportWidget::eventFilter(QObject *obj, QEvent *event)
{
  if (m_floating && obj == parentWidget())
  {
    if (event->type() == QEvent::Close || event->type() == QEvent::Hide ||
        event->type() == QEvent::Destroy)
    {
      this->hide();
    }
    else if (event->type() == QEvent::Move || event->type() == QEvent::Resize)
    {
      repositionToParent();
    }
  }
  return QWidget::eventFilter(obj, event);
}

void
ProgressReportWidget::fadeIn()
{
  if (!m_floating)
  {
    setVisible(true);
    return;
  }

  auto *eff = static_cast<QGraphicsOpacityEffect *>(graphicsEffect());
  m_fadeOutAnimation->stop();

  if (isVisible() &&
      (eff->opacity() == 1.0 || m_fadeInAnimation->state() == QAbstractAnimation::Running))
    return;

  // Delay showing this widget as a modal dialog if there is another modal window that we
  // might inadvertently block (e.g. SSH password prompt during loading)
  QWidget *other = QApplication::activeModalWidget();
  if(other && other != this)
  {
    QTimer::singleShot(100, this, &ProgressReportWidget::fadeIn);
    return;
  }

  setVisible(true);
  double op = eff->opacity();
  eff->setEnabled(true);
  m_fadeInAnimation->setStartValue(op);
  // m_fadeInAnimation->setDuration(static_cast<int>(250 * (1 - op)));
  m_fadeInAnimation->setDuration(0);
  m_fadeInAnimation->start();
}

void
ProgressReportWidget::fadeOutIfEmpty()
{
  if (!m_tasks.isEmpty())
    return;

  emit tasksEmpty();

  if (!m_floating)
    return;

  auto *eff = static_cast<QGraphicsOpacityEffect *>(graphicsEffect());
  eff->setEnabled(true);
  m_fadeOutAnimation->start();
}

void
ProgressReportWidget::startTask(const QString &id, const QString &label,
                                 bool reportsProgress, bool useTimeout)
{
  fadeIn();

  ProgressTask *task;
  if (!m_tasks.contains(id))
  {
    task = new ProgressTask;
    task->id = id;
    m_tasks[id] = task;
    createTaskUI(*task);
  }
  else
  {
    task = m_tasks[id];
  }

  task->label          = label;
  task->reportsProgress = reportsProgress;
  task->useTimeout     = useTimeout;
  task->widget->setLabel(label);

  if (useTimeout)
  {
    task->autoRemoveTimer.stop();
    task->autoRemoveTimer.setSingleShot(true);
    task->autoRemoveTimer.start(m_autoRemoveSecs * 1000);
    connect(&task->autoRemoveTimer, &QTimer::timeout, this, [=, this] { removeTask(id); });
  }

  // Show a spinner until the task reports a percentage. A task that reports
  // progress may not know it yet (e.g. a download waiting for the server).
  {
    task->spinnerDelayTimer.stop();
    task->spinnerDelayTimer.setSingleShot(true);
    task->spinnerDelayTimer.start(m_spinnerDelayMs);
    connect(&task->spinnerDelayTimer, &QTimer::timeout, this, [=] {
      if (task->progress < 0)
        task->widget->showSpinner();
    });
  }
}

void
ProgressReportWidget::recomputeSizeAndReposition()
{
  // Ensure layout recomputes
  m_layout->invalidate();
  m_layout->activate();

  // Resizing with m_layout->totalSizeHint() works!
  auto sz = m_layout->totalSizeHint();
  auto minsz = this->minimumSize();
  sz = sz.expandedTo(minsz);
  resize(sz);
  updateGeometry();
}

void
ProgressReportWidget::createTaskUI(ProgressTask &task)
{
  task.widget = new ProgressTaskWidget(task.label, this);
  connect(task.widget, &ProgressTaskWidget::cancelRequested, this, [&task] {
    task.cancelled = true;
  });
  m_layout->addWidget(task.widget);
  recomputeSizeAndReposition();
}

void
ProgressReportWidget::updateTaskLabel(const QString &id, const QString &label)
{
  if (!m_tasks.contains(id))
    return;
  m_tasks[id]->label = label;
  m_tasks[id]->widget->setLabel(label);
}

bool
ProgressReportWidget::updateTaskWithoutProgress(const QString &taskId)
{
  if (!m_tasks.contains(taskId))
    return true;

  auto *task = m_tasks[taskId];
  if (task->useTimeout)
    task->autoRemoveTimer.start(m_autoRemoveSecs * 1000);

  // Process events before we go back to the blocking computation
  QCoreApplication::processEvents();
  return !task->cancelled;
}

bool
ProgressReportWidget::updateTaskProgress(const QString &id, int pct)
{
  if (!m_tasks.contains(id))
    return true;
  auto *task = m_tasks[id];

  // If the task doesn't report progress, then just treat this as a regular update
  if (!task->reportsProgress)
    return updateTaskWithoutProgress(id);

  // Report the actual progress
  task->progress = pct;
  task->widget->showProgress(pct);

  if (task->useTimeout)
    task->autoRemoveTimer.start(m_autoRemoveSecs * 1000);

  // Process events before we go back to the blocking computation
  QCoreApplication::processEvents();
  return !task->cancelled;
}

void
ProgressReportWidget::finishTask(const QString &id)
{
  if (!m_tasks.contains(id))
    return;
  auto *task = m_tasks[id];

  // Mark task as finished
  task->widget->hideCancelButton();
  if(task->reportsProgress)
  {
    task->progress = 100;
    task->widget->showProgress(100);
  }
  else
  {
    task->widget->markSpinnerComplete();
  }

  // If at this point we are still fading in, then disable that effect,
  // so we don't have stacking effects (floating mode only)
  if (m_floating)
  {
    auto *effExisting = static_cast<QGraphicsOpacityEffect *>(graphicsEffect());
    if(effExisting->isEnabled())
    {
      effExisting->setOpacity(1.0);
      effExisting->setEnabled(false);
      m_fadeInAnimation->stop();
    }
  }

  // Start a timer to fade the task out and remove it
  auto *eff = new QGraphicsOpacityEffect(task->widget);
  task->widget->setGraphicsEffect(eff);
  eff->setOpacity(1.0);

  // Restart auto-removal
  task->fadeAndRemoveTimer.stop();
  task->fadeAndRemoveTimer.setSingleShot(true);
  task->fadeAndRemoveTimer.start(50);
  connect(&task->fadeAndRemoveTimer, &QTimer::timeout, this, [=, this] {
    double opacity = eff->opacity() - 0.05;
    if (opacity > 0)
    {
      eff->setOpacity(opacity);
      task->widget->repaint();
      task->fadeAndRemoveTimer.start(50);
    }
    else
    {
      task->widget->setGraphicsEffect(nullptr);
      task->widget->setVisible(false);
      removeTask(id);
    }
  });

  // Let the auto-remove timer remove the task
  // task->autoRemoveTimer.start(m_autoRemoveSecs * 1000);
}

void
ProgressReportWidget::showMessage(const QString &id, const QString &text, int msecs)
{
  fadeIn();

  ProgressTask *task;
  if (!m_tasks.contains(id))
  {
    task = new ProgressTask;
    task->id = id;
    task->useTimeout = false;
    m_tasks[id] = task;
    createTaskUI(*task);
    task->widget->hideCancelButton();
    task->widget->setObjectName(id);

    // When the time is up, the row fades out and is removed. The animation
    // belongs to the opacity effect, so if the message is shown again while
    // fading, removing the effect stops the animation too
    task->autoRemoveTimer.setSingleShot(true);
    connect(&task->autoRemoveTimer, &QTimer::timeout, this, [=, this] {
      auto *eff = new QGraphicsOpacityEffect(task->widget);
      task->widget->setGraphicsEffect(eff);
      auto *anim = new QPropertyAnimation(eff, "opacity", eff);
      anim->setDuration(500);
      anim->setStartValue(1.0);
      anim->setEndValue(0.0);
      connect(anim, &QPropertyAnimation::finished, this, [=, this] { removeTask(id); });
      anim->start();
    });
  }
  else
  {
    task = m_tasks[id];
    task->widget->setGraphicsEffect(nullptr);
  }

  task->label = text;
  task->widget->setLabel(text, ProgressTaskWidget::MAX_MESSAGE_WIDTH);
  task->autoRemoveTimer.start(msecs);
  recomputeSizeAndReposition();
}

void
ProgressReportWidget::removeTask(const QString &id)
{
  if (!m_tasks.contains(id))
    return;

  auto *task = m_tasks[id];
  removeTaskUI(*task);
  m_tasks.remove(id);
  delete task;

  fadeOutIfEmpty();
}

void
ProgressReportWidget::removeTaskUI(ProgressTask &task)
{
  // task.widget->fadeOutAndDelete();
  m_layout->removeWidget(task.widget);
  task.widget->deleteLater();
  recomputeSizeAndReposition();
}

ProgressTaskWidget::ProgressTaskWidget(const QString &label, QWidget *parent)
  : QWidget(parent)
{
  auto *layout = new QHBoxLayout(this);
  layout->setContentsMargins(0,0,0,0);
  textLabel = new QLabel(this);
  textLabel->setObjectName("textLabel");
  setLabel(label);

  // The bar is shown with the first percentage, the spinner until then
  progressBar = new QProgressBar(this);
  progressBar->setRange(0, 100);
  progressBar->setVisible(false);

  progressBar->setFixedWidth(100);
  progressBar->setFixedHeight(16);

  spinner = new Spinner(this);
  spinner->setVisible(false);

  cancelButton = new QPushButton(QStringLiteral("✕"), this);
  cancelButton->setFixedSize(16, 16);
  cancelButton->setFlat(true);
  cancelButton->setStyleSheet("QPushButton { color: rgba(255,255,255,180); font-size: 10px; padding: 0; }");
  connect(cancelButton, &QPushButton::clicked, this, &ProgressTaskWidget::cancelRequested);
  QSizePolicy sp = cancelButton->sizePolicy();
  sp.setRetainSizeWhenHidden(true);
  cancelButton->setSizePolicy(sp);

  layout->addWidget(textLabel);
  layout->addWidget(progressBar);
  layout->addWidget(spinner);
  layout->addWidget(cancelButton);

  // Fade in
  /*
  auto *eff = new QGraphicsOpacityEffect(this);
  setGraphicsEffect(eff);
  auto *anim = new QPropertyAnimation(eff, "opacity");
  anim->setDuration(200);
  anim->setStartValue(0.0);
  anim->setEndValue(1.0);
  anim->start(QAbstractAnimation::DeleteWhenStopped);
*/
}

void
ProgressTaskWidget::setLabel(const QString &txt, int maxWidth)
{
  // Long labels (e.g. file names) are shortened in the middle so that the
  // progress indicator stays in view; the full text is in the tooltip
  QString elided = textLabel->fontMetrics().elidedText(txt, Qt::ElideMiddle, maxWidth);
  textLabel->setText(elided);
  textLabel->setToolTip(elided != txt ? txt : QString());
}

void
ProgressTaskWidget::showProgress(int pct)
{
  progressBar->setVisible(true);
  spinner->setVisible(false);
  progressBar->setValue(pct);
}

void
ProgressTaskWidget::showSpinner()
{
  progressBar->setVisible(false);
  spinner->setVisible(true);
}

void
ProgressTaskWidget::markSpinnerComplete()
{
  spinner->setComplete();
}

void
ProgressTaskWidget::hideCancelButton()
{
  cancelButton->setVisible(false);
}

void
ProgressTaskWidget::fadeOutAndDelete()
{
  /*
  auto *eff = new QGraphicsOpacityEffect(this);
  setGraphicsEffect(eff);

  auto *anim = new QPropertyAnimation(eff, "opacity");
  anim->setDuration(200);
  anim->setStartValue(1.0);
  anim->setEndValue(0.0);

  // connect(anim, &QPropertyAnimation::finished, this, [this] { delete this; });
  connect(anim, &QPropertyAnimation::finished, [=]() {
    this->setVisible(false);
    this->setGraphicsEffect(nullptr);
    this->deleteLater();
  });

  anim->start(QAbstractAnimation::DeleteWhenStopped);
*/
  this->setVisible(false);
  this->deleteLater();
}

QSize
ProgressTaskWidget::minimumSizeHint() const
{
  return QSize(300, 16);
}

Spinner::Spinner(QWidget *parent)
  : QWidget(parent)
  , angle(0)
{
  timer = new QTimer(this);
  connect(timer, &QTimer::timeout, this, [this] {
    angle = (angle + 30) % 360;
    update();
  });
  timer->start(100);
  setFixedSize(16, 16);
  complete = false;
}

QSize
Spinner::sizeHint() const
{
  return QSize(16, 16);
}

QSize
Spinner::minimumSizeHint() const
{
  return sizeHint();
}

void
Spinner::setComplete()
{
  this->complete = true;
}

void
Spinner::paintEvent(QPaintEvent *)
{
  QPainter p(this);
  p.setRenderHint(QPainter::Antialiasing);
  if(!complete)
  {
    p.translate(width() / 2, height() / 2);
    p.rotate(angle);
    p.setBrush(Qt::gray);
    p.drawEllipse(QPoint(6, 0), 3, 3);
  }
  else
  {
    p.setBrush(Qt::green);
    p.drawEllipse(rect().center(), 6, 6);
  }
}

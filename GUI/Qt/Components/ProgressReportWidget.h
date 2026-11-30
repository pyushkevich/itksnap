#ifndef PROGRESSREPORTWIDGET_H
#define PROGRESSREPORTWIDGET_H

#pragma once


#include <QWidget>
#include <QMap>
#include <QTimer>

class QLabel;
class QProgressBar;
class QPushButton;
class QVBoxLayout;
class QPropertyAnimation;
class QGraphicsOpacityEffect;

// A tiny spinner – you can replace with QMovie/GIF if preferred
class Spinner : public QWidget
{
  Q_OBJECT
public:
  explicit Spinner(QWidget *parent = nullptr);

  virtual QSize sizeHint() const override;
  virtual QSize minimumSizeHint() const override;
  void setComplete();
protected:
  void paintEvent(QPaintEvent *) override;

private:
  int     angle;
  bool    complete;
  QTimer *timer;
};


// Row widget
class ProgressTaskWidget : public QWidget
{
  Q_OBJECT
public:
  static constexpr int MAX_LABEL_WIDTH = 240; // pixels
  static constexpr int MAX_MESSAGE_WIDTH = 480; // pixels, for messages

  explicit ProgressTaskWidget(const QString &label, QWidget *parent = nullptr);

  void setLabel(const QString &txt, int maxWidth = MAX_LABEL_WIDTH);
  void showProgress(int pct);
  void showSpinner();
  void markSpinnerComplete();
  void hideCancelButton();

  void fadeOutAndDelete();
  virtual QSize minimumSizeHint() const override;

signals:
  void cancelRequested();

private:
  QLabel       *textLabel;
  QProgressBar *progressBar;
  Spinner      *spinner;
  QPushButton  *cancelButton;
};

// Data object describing task state
struct ProgressTask
{
  QString             id;
  QString             label;
  bool                reportsProgress = false;
  bool                useTimeout      = true;
  bool                cancelled       = false;
  int                 progress = -1; // -1 => unknown
  QTimer              spinnerDelayTimer;
  QTimer              autoRemoveTimer;
  QTimer              fadeAndRemoveTimer;
  ProgressTaskWidget *widget = nullptr;
};

class ProgressReportWidget : public QWidget
{
  Q_OBJECT
public:
  /** floating=true: frameless overlay positioned relative to parent window.
   *  floating=false: plain embedded widget suitable for use inside a layout
   *  or dialog; no repositioning, no fade animations. */
  explicit ProgressReportWidget(QWidget *parent = nullptr, bool floating = true);

  void startTask(const QString &taskId, const QString &label,
                 bool reportsProgress = false, bool useTimeout = true);
  void updateTaskLabel(const QString &taskId, const QString &label);
  bool updateTaskWithoutProgress(const QString &taskId);
  bool updateTaskProgress(const QString &taskId, int percent);
  void finishTask(const QString &taskId);

  /** Show a short message, with no spinner or cancel button, that fades out
   *  after a while. Showing a message with the same id again replaces the
   *  text and starts the time over, rather than adding a row. */
  void showMessage(const QString &messageId, const QString &text, int msecs = 2000);

  void setAutoRemoveSecs(int secs);
  void setSpinnerDelayMs(int ms);

  bool hasTasks() const { return !m_tasks.isEmpty(); }

  virtual bool event(QEvent *event) override;
  virtual bool eventFilter(QObject *obj, QEvent *event) override;

signals:
  /** Emitted when the last active task is removed. */
  void tasksEmpty();

private:
  void createTaskUI(ProgressTask &task);
  void removeTaskUI(ProgressTask &task);
  void removeTask(const QString &taskId);
  void repositionToParent();

  bool                          m_floating = true;
  QVBoxLayout                  *m_layout;
  QMap<QString, ProgressTask *> m_tasks;

  int m_autoRemoveSecs = 4; // seconds
  int m_spinnerDelayMs = 500;

  // Opacity effect - only set on fade in and fade out
  QGraphicsOpacityEffect *m_opacityEffect = nullptr;

  // Animations for fade in / fade out
  QPropertyAnimation *m_fadeInAnimation, *m_fadeOutAnimation;

  // Fade-in/out for main widget
  void fadeIn();
  void fadeOutIfEmpty();
  void recomputeSizeAndReposition();
};

#endif // PROGRESSREPORTWIDGET_H

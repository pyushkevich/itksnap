// Test: commands that stop to ask the user something, without a GUI.
//
// Tasks ask questions, and a "view" that is written into this test answers. We
// check that:
//
//   - a task goes on with the answer, or without one if the user cancels
//   - there is one question at a time, and old or wrong answers are ignored
//   - an answer is dropped if what the question was about changed, and only then
//   - tasks can wait for other tasks, and exceptions reach the caller
//   - the view can answer right away, or later
//   - tasks that still wait are cleaned up when we quit

#include "ColorMap.h"
#include "GenericImageData.h"
#include "GlobalState.h"
#include "GlobalUIModel.h"
#include "ImageIODelegates.h"
#include "IRISApplication.h"
#include "IRISException.h"
#include "itkCommand.h"
#include "itksys/SystemTools.hxx"
#include "LabelImageWrapper.h"
#include "SegmentationUpdateIterator.h"
#include "SystemInterface.h"
#include "UIReporterDelegates.h"
#include "UserRequestQueue.h"
#include <functional>
#include <iostream>

// Many tests have classes with these names, and they are all in one program
namespace
{
class DummySystemInfoDelegate : public SystemInfoDelegate
{
public:
  DummySystemInfoDelegate(const char *argv0, std::string dataDir)
    : m_ExecutableName(argv0), m_DataDir(dataDir) {}

  std::string GetApplicationDirectory() override
  { return itksys::SystemTools::GetFilenamePath(m_ExecutableName); }

  std::string GetApplicationFile() override { return m_ExecutableName; }
  std::string GetApplicationPermanentDataLocation() override { return m_DataDir; }
  std::string GetUserDocumentsLocation() override { return m_DataDir; }
  std::string GetTempDirectory() override { return m_DataDir; }
  std::string EncodeServerURL(const std::string &url) override { return url; }

  void LoadResourceAsImage2D(std::string, GrayscaleImage *) override {}
  void LoadResourceAsRegistry(std::string, Registry &) override {}
  void WriteRGBAImage2D(std::string, RGBAImageType *) override {}

protected:
  std::string m_ExecutableName, m_DataDir;
};

class DummyColorMapPresetNameSource : public AbstractColorMapPresetNameSource
{
public:
  std::string GetPresetName(ColorMap::SystemPreset preset, bool) override
  { return "Color Map " + std::to_string(static_cast<int>(preset)); }
};

static int n_failed = 0;

static void check(bool condition, const std::string &what)
{
  std::cout << (condition ? "  ok    " : "  FAIL  ") << what << std::endl;
  n_failed += !condition;
}

// Counts the tasks that exist, to see that they are cleaned up
struct Alive
{
  static int count;
  Alive() { count++; }
  ~Alive() { count--; }
};
int Alive::count = 0;

typedef UserRequestQueue             Queue;
typedef AddOrNewObjectRequest::Answer Choice;

static Task<> AskText(Queue *q, std::string *log, int depends_on = UIStateSnapshot::MAIN_IMAGE)
{
  Alive alive;
  *log += "ask ";
  auto text = co_await q->Ask(AnnotationTextRequest{ 1 }, depends_on);
  *log += text ? "[" + *text + "]" : "none";
}

static Task<std::string> AskBoth(Queue *q)
{
  Alive alive;
  auto  text = co_await q->Ask(AnnotationTextRequest{ 2 });
  auto  choice = co_await q->Ask(AddOrNewObjectRequest{});
  if (!text || !choice)
    throw IRISException("no answer");
  co_return *text + (*choice == Choice::ADD ? "+add" : "+new");
}

static Task<> Outer(Queue *q, std::string *log, bool catch_it)
{
  Alive alive;
  if (!catch_it)
  {
    *log += co_await AskBoth(q);
    co_return;
  }
  try
  {
    *log += co_await AskBoth(q);
  }
  catch (IRISException &)
  {
    *log += "caught";
  }
}

static Task<> DontAsk(std::string *log, bool fail)
{
  if (fail)
    throw IRISException("failed at once");
  *log += "done";
  co_return;
}

static Task<int> One() { co_return 1; }

static Task<> Loop(int n, std::string *log)
{
  int sum = 0;
  for (int i = 0; i < n; i++)
    sum += co_await One();
  *log += std::to_string(sum);
}

static Task<> StartAnother(Queue *q, std::string *log)
{
  q->Run(AskText(q, log));
  *log += "outer ";
  co_return;
}

static Task<> Quit(Queue *q, std::string *log)
{
  Alive alive;
  q->DropAll();
  *log += "still here ";
  co_await q->Ask(AnnotationTextRequest{ 0 });
  *log += "never";
}

static bool Throws(std::function<void()> f)
{
  try { f(); }
  catch (IRISException &) { return true; }
  return false;
}

static void RunTests(IRISApplication *driver, const std::string &datadir)
{
  SmartPtr<Queue> q = Queue::New();
  q->SetDriver(driver);
  int  n_events = 0;
  auto counter = itk::CStyleCommand::New();
  counter->SetCallback([](itk::Object *, const itk::EventObject &, void *n) { (*static_cast<int *>(n))++; });
  counter->SetClientData(&n_events);
  unsigned long counter_tag = q->AddObserver(UserRequestChangeEvent(), counter);
  std::string log;
  auto answer = [&](std::string text) { return q->Answer<AnnotationTextRequest>(q->GetCurrentId(), text); };

  std::cout << "Answer and cancel" << std::endl;
  q->Run(AskText(q, &log));
  check(log == "ask " && Alive::count == 1 && n_events == 1, "the task stops at the question");
  const auto *r = q->GetCurrentRequest() ? std::get_if<AnnotationTextRequest>(q->GetCurrentRequest()) : nullptr;
  check(r && r->view == 1, "the view sees the question and its facts");
  check(!q->Answer<AddOrNewObjectRequest>(q->GetCurrentId(), Choice::ADD), "the answer to another question is ignored");
  unsigned long old_id = q->GetCurrentId();
  check(answer("hello") && log == "ask [hello]", "the task goes on with the answer");
  check(Alive::count == 0 && !q->GetCurrentRequest() && n_events == 2, "and is gone when it is done");
  log = "";
  q->Run(AskText(q, &log));
  check(!q->Answer<AnnotationTextRequest>(old_id, "late") && !q->Cancel(old_id) && log == "ask ",
        "the id of an older question is ignored");
  check(q->Cancel(q->GetCurrentId()) && log == "ask none", "cancel gives no answer");
  check(!q->Cancel(q->GetCurrentId()), "with no question, there is nothing to cancel");

  std::cout << "Two at a time" << std::endl;
  std::string log2;
  log = "";
  n_events = 0;
  q->Run(AskText(q, &log));
  q->Run(AskText(q, &log2));
  check(n_events == 1, "the second question waits for the first");
  answer("a");
  check(log == "ask [a]" && log2 == "ask " && n_events == 2, "then it is its turn");
  answer("b");
  check(log2 == "ask [b]" && Alive::count == 0, "and it gets its own answer");

  std::cout << "Tasks in tasks" << std::endl;
  log = "";
  q->Run(Outer(q, &log, false));
  answer("x");
  check(q->Answer<AddOrNewObjectRequest>(q->GetCurrentId(), Choice::NEW) && log == "x+new", "the inner task returns a value");
  log = "";
  q->Run(Outer(q, &log, true));
  answer("x");
  q->Cancel(q->GetCurrentId());
  check(log == "caught", "its exceptions can be caught in the outer one");
  q->Run(Outer(q, &log, false));
  answer("x");
  check(Throws([&] { q->Cancel(q->GetCurrentId()); }), "or come out of the call that made it go on");
  check(Throws([&] { q->Run(DontAsk(&log, true)); }), "or of Run(), before the first question");
  log = "";
  q->Run(DontAsk(&log, false));
  check(log == "done" && Alive::count == 0, "a task does not have to ask");
  log = "";
  q->Run(Loop(100000, &log));
  check(log == "100000", "a loop of tasks does not run out of stack");
  log = "";
  q->Run(StartAnother(q, &log));
  check(log == "ask outer " && answer("y") && log == "ask outer [y]", "a task can start another one");

  std::cout << "Changes in the meantime" << std::endl;
  GlobalState *gs = driver->GetGlobalState();
  struct Change { int part; std::string name; std::function<void()> make; };
  IRISWarningList wl;
  const Change changes[] = {
    { UIStateSnapshot::CURSOR, "cursor", [&] { driver->SetCursorPosition(driver->GetCursorPosition() + Vector3i(1, 0, 0)); } },
    { UIStateSnapshot::TOOL, "tool", [&] { gs->SetToolbarMode(gs->GetToolbarMode() == ROI_MODE ? CROSSHAIRS_MODE : ROI_MODE); } },
    { UIStateSnapshot::ACTIVE_LABEL, "active label", [&] { gs->SetDrawingColorLabel(gs->GetDrawingColorLabel() == 2 ? 3 : 2); } },
    { UIStateSnapshot::SEGMENTATION, "segmentation", [&] {
        SegmentationUpdateIterator it(driver->GetSelectedSegmentationLayer(),
          driver->GetSelectedSegmentationLayer()->GetBufferedRegion(), 5, DrawOverFilter(PAINT_OVER_ALL, 0));
        for (; !it.IsAtEnd(); ++it) it.PaintAsForeground();
        it.Finalize("test"); } },
    { UIStateSnapshot::LAYERS, "layers", [&] { driver->OpenImage((datadir + "/MRIcrop-orig.gipl.gz").c_str(), OVERLAY_ROLE, wl); } },
  };
  for (const Change &c : changes)
  {
    log = log2 = "";
    UIStateSnapshot before(driver);
    q->Run(AskText(q, &log, c.part));
    q->Run(AskText(q, &log2, 127 & ~c.part));
    c.make();
    int found = before.GetChanges(UIStateSnapshot(driver));
    answer("a");
    answer("b");
    check(found == c.part && log == "ask none" && log2 == "ask [b]",
          "a change of " + c.name + " only matters to questions that depend on it (" + std::to_string(found) + ")");
  }
  log = "";
  q->Run(AskText(q, &log));
  driver->UnloadMainImage();
  answer("a");
  check(log == "ask none", "an answer after the image was closed is dropped");

  std::cout << "Answers right from the event" << std::endl;
  auto host = itk::CStyleCommand::New();
  host->SetClientData(q.GetPointer());
  host->SetCallback([](itk::Object *, const itk::EventObject &, void *p) {
    Queue *q = static_cast<Queue *>(p);
    if (!q->GetCurrentRequest())
      return;
    unsigned long id = q->GetCurrentId();
    if (std::holds_alternative<AnnotationTextRequest>(*q->GetCurrentRequest()))
      q->Answer<AnnotationTextRequest>(id, "now");
    else
      q->Answer<AddOrNewObjectRequest>(id, Choice::ADD);
  });
  unsigned long host_tag = q->AddObserver(UserRequestChangeEvent(), host);
  log = "";
  q->Run(Outer(q, &log, false));
  check(log == "now+add" && Alive::count == 0, "a view that blocks works too");
  q->RemoveObserver(host_tag);

  std::cout << "Quitting" << std::endl;
  log = log2 = "";
  n_events = 0;
  q->Run(Outer(q, &log, true));
  q->Run(AskText(q, &log2));
  check(Alive::count == 3, "three tasks wait");
  q->DropAll();
  check(Alive::count == 0 && log == "" && log2 == "ask " && !q->GetCurrentRequest() && n_events == 2,
        "they are dropped without going on");
  log = "";
  q->Run(Quit(q, &log));
  check(log == "still here " && Alive::count == 0 && !q->GetCurrentRequest(), "a task can drop them all, itself included");
  q->Run(Outer(q, &log, false));
  q->RemoveObserver(counter_tag);
  q = nullptr;
  check(Alive::count == 0, "and nothing is left behind with the queue");
}

} // namespace

int UserRequestTest(int argc, char *argv[])
{
  if (argc < 3)
  {
    std::cerr << "Usage: " << argv[0] << " <testdata_dir> <temp_dir>" << std::endl;
    return EXIT_FAILURE;
  }

  std::string datadir = argv[1];
  DummySystemInfoDelegate sidel(argv[0], argv[2]);
  SystemInterface::SetSystemInfoDelegate(&sidel);
  DummyColorMapPresetNameSource color_map_source;
  ColorMap::SetColorMapPresetNameSource(&color_map_source);

  try
  {
    SmartPtr<GlobalUIModel> gui = GlobalUIModel::New();
    IRISWarningList         wl;
    gui->GetDriver()->OpenImage((datadir + "/MRIcrop-orig.gipl.gz").c_str(), MAIN_ROLE, wl);
    RunTests(gui->GetDriver(), datadir);
  }
  catch (std::exception &exc)
  {
    std::cerr << "Exception: " << exc.what() << std::endl;
    return EXIT_FAILURE;
  }

  std::cout << (n_failed ? "FAILED" : "PASSED") << std::endl;
  return n_failed ? EXIT_FAILURE : EXIT_SUCCESS;
}

// Test: the AI brush's objects (DLSObjectInteractionModel, #217), with a fake
// deep learning server. A click adds (or removes) a ball of radius 3, a
// scribble or lasso adds (or removes) its voxels, and every call is recorded.
//
//   1. Clicks on background start objects; a click that touches no object
//      while one is selected asks whether to add or start a new one.
//   2. A click on an object selects it without running the model.
//   3. Objects never merge: a stroke that runs into another object leaves its
//      voxels alone, and a stroke that starts on another object works on it.
//   4. Picking (Ctrl/Cmd+click) selects an object of another label and makes
//      its label active; a plain click inside it places a point instead.
//   5. Undo and redo bring back the segmentation, the object ids and the
//      selected object at its step, and its label.
//   6. After an undo, the same click puts the server back to the earlier
//      state (the mask and prompts so far) and gives the same result.
//   7. A manual edit of the selected object becomes a step of its own.
//   8. A session ended by the server is started again and the state restored.
//   9. Exclude clicks with nothing selected, and cancelling, change nothing.
//  10. An uncovered voxel goes back to what was under it when it was last
//      covered, also after manual edits and undo.
//  11. Loading a segmentation forgets the objects.
//  12. Without objects (DLSSimpleInteractionModel), the backend applies the
//      result itself; models without restore get the simple model. The AI
//      brush and lasso don't paint what is drawn, but show it, and the
//      result is the only undo point.
//  13. The real backend (DeepLearningSegmentationModel) doesn't hold on to
//      the image it segments.
//  14. Objects picked from regions and never worked on are dropped, unless
//      undo or redo can still select them.
//  15. Going to another time point forgets the objects and drops their ids:
//      back again, their voxels select as regions, and undo and redo of their
//      steps only change the labels. Voxels of an object painted over with
//      another label select as a region too.
//  16. The list of models a server sends is read with the models' information
//      cards (itksnap-dls 0.1.8), which may be missing or partial, and the
//      card of the model chosen in the preferences is there to show.
//  17. While the add-or-new question is open, other prompts are ignored. The
//      prompt is dropped if the selection, the label or the segmentation
//      changes before the answer, and a server that fails after the answer is
//      reported to whoever gave it.

#include "GlobalUIModel.h"
#include "IRISApplication.h"
#include "GenericImageData.h"
#include "LabelImageWrapper.h"
#include "DLSObjectInteractionModel.h"
#include "DLSSimpleInteractionModel.h"
#include "DeepLearningSegmentationModel.h"
#include "SegmentationUpdateIterator.h"
#include "GlobalState.h"
#include "GenericSliceModel.h"
#include "SliceWindowCoordinator.h"
#include "PaintbrushModel.h"
#include "SliceInteractionCoordinator.h"
#include "PolygonDrawingModel.h"
#include "PaintbrushSettingsModel.h"
#include "PolygonSettingsModel.h"
#include "UndoDataManager.h"
#include "UserRequestQueue.h"
#include "DLSObjectRenderer.h"
#include "ImageCoordinateTransform.h"
#include <chrono>
#include "UIReporterDelegates.h"
#include "ImageIODelegates.h"
#include "IRISException.h"
#include "SystemInterface.h"
#include "ColorMap.h"
#include "itksys/SystemTools.hxx"
#include <itkImageRegionIteratorWithIndex.h>
#include <deque>
#include <iostream>
#include <random>
#include <set>
#include <sstream>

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

class DummyViewportReporter : public ViewportSizeReporter
{
public:
  irisITKObjectMacro(DummyViewportReporter, ViewportSizeReporter)

  bool CanReportSize() override { return true; }
  Vector2ui GetViewportSize() override { return Vector2ui(600, 400); }
  float GetViewportPixelRatio() override { return 2.0f; }
  Vector2ui GetLogicalViewportSize() override { return Vector2ui(300, 200); }

protected:
  DummyViewportReporter() {}
};

typedef DLSMask::MaskImage MaskImage;
typedef DLSObjectInteractionModel Model;

// A fake server: its state is a mask, and it records what it was asked
class FakeBackend : public AbstractDLSBackend
{
public:
  explicit FakeBackend(const itk::ImageBase<3> *reference) : m_Reference(reference) {}

  // The segmentation was replaced: work on the new one
  void SetReference(const itk::ImageBase<3> *reference) { m_Reference = reference; m_Mask = nullptr; }

  void Prepare(const std::string &model_id, ImageWrapperBase *, int) override
  {
    context = model_id;
    if(!m_Mask)
      {
      m_Mask = this->Empty();
      m_Generation++;
      calls.push_back("prepare (new session)");
      }
  }

  unsigned long GetStateGeneration() const override { return m_Generation; }

  DLSMask Interact(const Prompt &p) override
  {
    // Called while the model waits for us, like it would wait for a server
    if(on_interact)
      on_interact();

    if(lose_session)
      {
      // The server ended the session: the next Prepare starts a new one
      lose_session = false;
      m_Mask = nullptr;
      calls.push_back("interact: session lost");
      throw SessionLostException();
      }

    // A result made by the test, if there is one, or else the ball or stroke
    if(next_result)
      {
      m_Mask = next_result;
      next_result = nullptr;
      m_Generation++;
      calls.push_back("prepared result");
      return DLSMask::FromImage(m_Mask);
      }
    this->Paint(m_Mask, p, p.foreground ? 1 : 0);
    m_Generation++;
    std::ostringstream oss;
    oss << (p.type == Prompt::POINT ? "point " : "stroke ") << (p.foreground ? "+" : "-");
    calls.push_back(oss.str());
    return DLSMask::FromImage(m_Mask);
  }

  void Reset() override
  {
    m_Mask = this->Empty();
    m_Generation++;
    calls.push_back("reset");
  }

  void RestoreState(const DLSMask &mask, const std::vector<Prompt> &prompts) override
  {
    m_Mask = mask.IsEmpty() ? this->Empty() : mask.ToImage(m_Reference);
    m_Generation++;
    last_restore_voxels = Count(m_Mask);
    last_restore_prompts = prompts.size();
    calls.push_back("restore " + std::to_string(last_restore_voxels) + " voxels, " +
                    std::to_string(prompts.size()) + " prompts");
  }

  static size_t Count(MaskImage *m)
  {
    size_t n = 0;
    for(itk::ImageRegionConstIterator<MaskImage> it(m, m->GetBufferedRegion()); !it.IsAtEnd(); ++it)
      n += it.Get() ? 1 : 0;
    return n;
  }

  std::vector<std::string> calls;
  std::string context;
  IRISApplication *driver = nullptr;
  bool lose_session = false;
  std::function<void()> on_interact;
  SmartPtr<MaskImage> next_result;
  size_t last_restore_voxels = 0, last_restore_prompts = 0;

private:
  // Set the ball of radius 3 around a point, or the stroke, to v
  void Paint(MaskImage *m, const Prompt &p, unsigned char v)
  {
    SmartPtr<MaskImage> stroke = p.type == Prompt::POINT ? nullptr : p.mask.ToImage(m_Reference);
    itk::ImageRegionIteratorWithIndex<MaskImage> it(m, m->GetBufferedRegion());
    for(; !it.IsAtEnd(); ++it)
      {
      auto idx = it.GetIndex();
      if(p.type == Prompt::POINT)
        {
        int d2 = 0;
        for(unsigned int d = 0; d < 3; d++)
          d2 += (idx[d] - p.point[d]) * (idx[d] - p.point[d]);
        if(d2 <= 9)
          it.Set(v);
        }
      else if(stroke->GetPixel(idx))
        it.Set(v);
      }
  }

  SmartPtr<MaskImage> Empty()
  {
    SmartPtr<MaskImage> m = MaskImage::New();
    m->CopyInformation(m_Reference);
    m->SetRegions(m_Reference->GetLargestPossibleRegion());
    m->Allocate();
    m->FillBuffer(0);
    return m;
  }

  const itk::ImageBase<3> *m_Reference;
  SmartPtr<MaskImage> m_Mask;
  unsigned long m_Generation = 0;
};

typedef AddOrNewObjectRequest::Answer Choice;

// Answers the add-or-new question from a script, right away, or leaves it open
class ScriptedChoices
{
public:
  explicit ScriptedChoices(UserRequestQueue *queue) : m_Queue(queue)
  {
    m_Tag = queue->AddObserver(UserRequestChangeEvent(), [this](const itk::EventObject &) {
      if(!m_Queue->GetCurrentRequest())
        return;
      asked++;
      if(!hold)
        this->Reply();
    });
  }
  ~ScriptedChoices() { m_Queue->RemoveObserver(m_Tag); }

  // Give the next answer in the script. An empty one cancels
  bool Reply()
  {
    std::optional<Choice> c = Choice::ADD;
    if(!answers.empty())
      {
      c = answers.front();
      answers.pop_front();
      }
    unsigned long id = m_Queue->GetCurrentId();
    return c ? m_Queue->Answer<AddOrNewObjectRequest>(id, *c) : m_Queue->Cancel(id);
  }

  std::deque<std::optional<Choice>> answers;
  int asked = 0;
  bool hold = false;

private:
  SmartPtr<UserRequestQueue> m_Queue;
  unsigned long m_Tag;
};

static int n_failures = 0;

static void check(bool condition, const std::string &what)
{
  std::cout << (condition ? "  ok    " : "  FAIL  ") << what << std::endl;
  if(!condition)
    n_failures++;
}

static Model::Interaction Click(const Vector3i &p, bool fg = true)
{
  Model::Interaction it;
  it.prompt.point = p;
  it.prompt.foreground = fg;
  return it;
}

// A stroke along x, from a point, as a scribble mask
static Model::Interaction Stroke(const itk::ImageBase<3> *ref, const Vector3i &from, int length)
{
  Model::Interaction it;
  it.prompt.type = AbstractDLSBackend::Prompt::SCRIBBLE;
  it.prompt.point = from;
  it.prompt.mask = DLSMask(ref->GetLargestPossibleRegion());
  it.prompt.mask.AppendRun(to_itkIndex(from), length);
  return it;
}

} // namespace

int DLSObjectInteractionModelTest(int argc, char *argv[])
{
  if(argc < 3)
    {
    std::cerr << "Usage: " << argv[0] << " DLSObjectInteractionModelTest <testdata_dir> <temp_dir>" << std::endl;
    return EXIT_FAILURE;
    }

  std::string datadir = argv[1];
  std::string tmpdir = std::string(argv[2]) + "/DLSObjectInteractionModelTest";
  itksys::SystemTools::RemoveADirectory(tmpdir);
  itksys::SystemTools::MakeDirectory(tmpdir);

  DummySystemInfoDelegate sidel(argv[0], tmpdir);
  SystemInterface::SetSystemInfoDelegate(&sidel);
  DummyColorMapPresetNameSource color_map_source;
  ColorMap::SetColorMapPresetNameSource(&color_map_source);

  try
    {
    SmartPtr<GlobalUIModel> gui = GlobalUIModel::New();
    IRISApplication        *driver = gui->GetDriver();
    GlobalState            *gs = driver->GetGlobalState();
    IRISWarningList         wl;

    // MRIcrop (78 x 110 x 64) with a blank segmentation
    driver->OpenImage((datadir + "/MRIcrop-orig.gipl.gz").c_str(), MAIN_ROLE, wl);
    LabelImageWrapper *seg = driver->GetSelectedSegmentationLayer();
    const itk::ImageBase<3> *ref = seg->GetImage();

    FakeBackend backend(ref);
    backend.driver = driver;
    ScriptedChoices choices(gui->GetUserRequestQueue());
    SmartPtr<Model> model = Model::New();
    model->SetParentModel(gui);
    model->SetBackend(&backend);

    auto label_at = [&](const Vector3i &p) { return seg->GetImage()->GetPixel(to_itkIndex(p)); };
    auto id_at = [&](const Vector3i &p) {
      auto *ids = seg->GetObjectIdImage();
      return ids ? ids->GetPixel(to_itkIndex(p)) : 0;
    };
    auto selected_id = [&]() { return model->GetSelectedObject() ? (int) model->GetSelectedObject()->id : 0; };
    auto label_count = [&](LabelType l) {
      size_t n = 0;
      for(itk::ImageRegionConstIterator<LabelImageWrapper::ImageType> it(seg->GetImage(), seg->GetImage()->GetBufferedRegion());
          !it.IsAtEnd(); ++it)
        n += it.Get() == l ? 1 : 0;
      return n;
    };

    std::cout << "Masks" << std::endl;
    {
    // Voxels with gaps along x, an empty row and an empty slice in the box
    SmartPtr<MaskImage> m = MaskImage::New();
    m->CopyInformation(ref);
    m->SetRegions(ref->GetLargestPossibleRegion());
    m->Allocate();
    m->FillBuffer(0);
    std::vector<itk::Index<3>> on = { {{ 10, 5, 3 }}, {{ 11, 5, 3 }}, {{ 15, 5, 3 }}, {{ 12, 7, 3 }}, {{ 30, 6, 5 }} };
    for(auto &v : on)
      m->SetPixel(v, 1);
    DLSMask mask = DLSMask::FromImage(m);
    auto bb = mask.GetBoundingBox();
    check(mask.GetCount() == on.size() && bb.GetIndex() == itk::Index<3>({{ 10, 5, 3 }}) &&
            bb.GetSize() == itk::Size<3>({{ 21, 3, 3 }}),
          "a mask has the voxels and their bounding box");
    auto region = ref->GetLargestPossibleRegion();
    bool contains = true;
    for(auto &v : on)
      contains &= mask.Contains(v);
    check(contains && !mask.Contains({{ 12, 5, 3 }}) && !mask.Contains({{ 0, 0, 0 }}),
          "and knows which voxels it contains");
    SmartPtr<MaskImage> back = mask.ToImage(ref);
    check(std::equal(m->GetBufferPointer(), m->GetBufferPointer() + m->GetPixelContainer()->Size(), back->GetBufferPointer()),
          "a mask made into an image and back is the same");
    DLSMask same = DLSMask::FromImage(back);
    m->SetPixel({{ 11, 5, 3 }}, 0);
    m->SetPixel({{ 13, 5, 3 }}, 1);
    DLSMask moved = DLSMask::FromImage(m);
    check(same == mask && moved != mask && DLSMask() == DLSMask(), "masks compare by their voxels");

    // The same voxels added in other ways: runs, offsets spanning rows, and
    // a run-length label image whose neighbouring voxels have different labels
    DLSMask runs(region);
    runs.AppendRun({{ 10, 5, 3 }}, 2);
    runs.Append({{ 15, 5, 3 }});
    runs.AppendRun({{ 12, 7, 3 }}, 1);
    runs.AppendRun({{ 30, 6, 5 }}, 1);
    check(runs == mask, "a mask made from runs is the same as one made from voxels");

    size_t nx = region.GetSize(0);
    DLSMask across(region), by_voxel(region);
    across.AppendOffsets(DLSMask::Offset(region, {{ 70, 2, 4 }}), 2 * nx + 3);
    for(size_t o = DLSMask::Offset(region, {{ 70, 2, 4 }}), i = 0; i < 2 * nx + 3; i++, o++)
      by_voxel.Append({{ (itk::IndexValueType) (o % nx), (itk::IndexValueType) ((o / nx) % region.GetSize(1)),
                         (itk::IndexValueType) (o / (nx * region.GetSize(1))) }});
    check(across == by_voxel && across.GetCount() == 2 * nx + 3 &&
            across.GetBoundingBox() == DLSMask::RegionType({{ 0, 2, 4 }}, {{ nx, 3, 1 }}),
          "offsets that span rows are split into runs along the rows");

    SmartPtr<LabelImageWrapper::ImageType> labels = LabelImageWrapper::ImageType::New();
    labels->CopyInformation(ref);
    labels->SetRegions(region);
    labels->Allocate();
    labels->FillBuffer(0);
    LabelType l = 3;
    for(auto &v : on)
      labels->SetPixel(v, l++);
    check(DLSMask::FromRLE(labels.GetPointer()) == mask, "a mask made from a label image's runs is the same");

    unsigned char row[8];
    mask.FillRow(5, 3, 9, 8, row);
    unsigned char expected[8] = { 0, 1, 1, 0, 0, 0, 1, 0 };
    unsigned char empty_row[4];
    mask.FillRow(4, 3, 9, 4, empty_row);
    check(std::equal(row, row + 8, expected) && std::count(empty_row, empty_row + 4, 0) == 4,
          "a row of a mask is filled in, also outside its bounding box");
    check(mask.GetFirstVoxel() == itk::Index<3>({{ 10, 5, 3 }}), "the first voxel is found");
    }

    Vector3i A(20, 30, 30), B(55, 80, 30), C(40, 55, 30);
    gs->SetDrawingColorLabel(1);
    gs->SetDrawOverFilter(DrawOverFilter(PAINT_OVER_ALL, 0));
    const size_t ball = 123;  // voxels in a ball of radius 3

    std::cout << "Starting objects" << std::endl;
    check(model->Interact(Click(A)) == Model::APPLIED && label_at(A) == 1 && label_count(1) == ball,
          "a click on background starts an object (" + model->GetLastReason() + ")");
    int idA = id_at(A);
    check(idA != 0 && selected_id() == idA, "the voxels get the object's id, and it is selected");
    check(seg->GetUndoManager()->PeekCommit(seg->GetUndoManager()->GetNumberOfCommits() - 1).GetPayload() != nullptr,
          "its undo point has a payload");

    choices.answers = { Choice::NEW };
    check(model->Interact(Click(B)) == Model::APPLIED && choices.asked == 1,
          "a click on background with an object selected asks (" + model->GetLastReason() + ")");
    int idB = id_at(B);
    check(idB != 0 && idB != idA && selected_id() == idB && label_count(1) == 2 * ball,
          "answering new starts another object, and the first is kept");

    std::cout << "Selecting" << std::endl;
    size_t n_calls = backend.calls.size();
    check(model->Interact(Click(A)) == Model::SELECTED && selected_id() == idA && backend.calls.size() == n_calls,
          "a click on an object selects it, without running the model");

    std::cout << "Hover" << std::endl;
    {
    // A is selected. The views are only told when the highlighted region
    // changes, not every time the mouse moves
    int n_hover = 0;
    unsigned long tag = model->AddObserver(Model::HoverChangeEvent(), [&](const itk::EventObject &) { n_hover++; });
    model->SetHover(0, B, false);
    const DLSMask *h = model->GetHoverMask(0);
    check(h && h->Contains(to_itkIndex(B)) && !model->GetHoverMask(1) && n_hover == 1,
          "the mouse over an object highlights it, in that view only");
    model->SetHover(0, Vector3i(B[0] + 1, B[1], B[2]), false);
    check(n_hover == 1, "moving within the object doesn't tell the views again");
    model->SetHover(0, A, false);
    check(!model->GetHoverMask(0) && n_hover == 2, "the selected object isn't highlighted");
    model->SetHover(0, B, false);
    model->ClearHover(1);
    check(model->GetHoverMask(0) != nullptr, "another view can't clear the highlight");
    model->ClearHover(0);
    check(!model->GetHoverMask(0) && n_hover == 4, "the view the mouse leaves clears it");
    model->RemoveObserver(tag);
    }

    std::cout << "Objects never merge" << std::endl;
    // A selected; a stroke from background next to B running into B
    Vector3i nearB(B[0] - 8, B[1], B[2]);
    check(model->Interact(Stroke(ref, nearB, 9)) == Model::APPLIED,
          "a stroke that runs into another object (" + model->GetLastReason() + ")");
    check(id_at(B) == idB && label_at(B) == 1, "leaves that object's voxels alone");
    check(selected_id() == idA, "and works on the selected object");

    check(model->Interact(Stroke(ref, B, 6)) == Model::APPLIED && selected_id() == idB,
          "a stroke that starts on another object selects it (" + model->GetLastReason() + ")");
    check(id_at(Vector3i(B[0] + 5, B[1], B[2])) == idB, "and extends it");

    // The whole stroke is the prompt, including the voxels in the selected
    // object that it doesn't paint (the brush and the lasso used to send only
    // what they painted, so that this asked)
    int n_asked = choices.asked;
    check(model->Interact(Stroke(ref, B, 12)) == Model::APPLIED && choices.asked == n_asked &&
            selected_id() == idB && id_at(Vector3i(B[0] + 11, B[1], B[2])) == idB,
          "a stroke that starts in the selected object adds to it without asking (" +
            model->GetLastReason() + ")");

    std::cout << "Other labels" << std::endl;
    gs->SetDrawingColorLabel(2);
    check(selected_id() == 0, "changing the active label deselects");
    check(model->Interact(Click(C)) == Model::APPLIED && label_at(C) == 2, "an object on label 2");
    int idC = id_at(C);
    gs->SetDrawingColorLabel(1);
    n_calls = backend.calls.size();
    check(model->Pick(C) && selected_id() == idC && gs->GetDrawingColorLabel() == 2 &&
            backend.calls.size() == n_calls,
          "picking selects it and makes label 2 active, without the server (" + model->GetLastReason() + ")");
    check(!model->Pick(Vector3i(5, 5, 5)) && selected_id() == idC, "picking the clear label selects nothing");

    gs->SetDrawingColorLabel(1);
    check(model->Interact(Click(C)) == Model::APPLIED && label_at(C) == 1,
          "a plain click inside an object of another label places a point (" + model->GetLastReason() + ")");
    int idC1 = id_at(C);
    check(idC1 != idC && selected_id() == idC1, "and starts an object of the active label");

    std::cout << "Undo and redo" << std::endl;
    driver->Undo();
    check(label_at(C) == 2 && id_at(C) == idC, "undo gives the voxels back to the label 2 object");
    check(selected_id() == 0, "and selects what was selected then: nothing, since changing the label deselected");
    driver->Redo();
    check(label_at(C) == 1 && id_at(C) == idC1 && selected_id() == idC1 && gs->GetDrawingColorLabel() == 1,
          "redo brings back the label 1 object, selected");
    driver->Undo();

    // A step of the label 2 object, then back to label 1, then undo that step
    model->Pick(C);
    Vector3i C2(C[0] + 4, C[1], C[2]);
    choices.answers = { Choice::ADD };
    check(model->Interact(Click(C2)) == Model::APPLIED && id_at(C2) == idC && model->GetSelectedObject()->k == 2,
          "a second step on the label 2 object");
    gs->SetDrawingColorLabel(1);
    driver->Undo();
    check(selected_id() == idC && model->GetSelectedObject()->k == 1 && gs->GetDrawingColorLabel() == 2 && label_at(C2) == 0,
          "undoing it selects the object again at its first step, and makes label 2 active");

    std::cout << "Undo, then the same click" << std::endl;
    gs->SetDrawingColorLabel(1);
    model->Interact(Click(A));  // select A again
    Vector3i A2(A[0] + 4, A[1], A[2]);
    model->Interact(Click(A2));  // a click in A adds to it
    size_t with_step = label_count(1);
    unsigned int k = model->GetSelectedObject()->k;
    driver->Undo();
    check(model->GetSelectedObject()->k == k - 1 && label_count(1) < with_step, "undo goes back a step");
    backend.calls.clear();
    model->Interact(Click(A2));
    check(!backend.calls.empty() && backend.calls.front().rfind("restore", 0) == 0,
          "the same click first puts the server back (" + (backend.calls.empty() ? "" : backend.calls.front()) + ")");
    check(backend.last_restore_prompts == k - 1, "with the prompts so far");
    check(label_count(1) == with_step, "and gives the same result");

    // The same click once more gives the same ball, so nothing changes. It is
    // still a step, with an undo point, whose name says it changed nothing
    auto last_undo_name = [&]() {
      auto *um = seg->GetUndoManager();
      return um->PeekCommit(um->GetNumberOfCommits() - 1).GetName();
    };
    check(last_undo_name() == "Deep learning point interaction",
          "a step's undo point is named after the interaction (" + last_undo_name() + ")");
    size_t n_commits = seg->GetUndoManager()->GetNumberOfCommits();
    model->Interact(Click(A2));
    check(label_count(1) == with_step && model->GetSelectedObject()->k == k + 1 &&
            seg->GetUndoManager()->GetNumberOfCommits() == n_commits + 1 &&
            last_undo_name() == "Deep learning point interaction (no change)",
          "a step that changes nothing still has an undo point, named so (" + last_undo_name() + ")");

    std::cout << "Manual edits" << std::endl;
    // Erase part of A by hand
    {
    auto *labels = seg->GetModifiableImage();
    auto *delta = new LabelImageWrapper::UndoManagerDelta();
    itk::ImageRegion<3> r({{ A[0] - 3, A[1] - 3, A[2] }}, {{ 7, 7, 1 }});
    delta->SetRegion(r);
    for(itk::ImageRegionIterator<LabelImageWrapper::ImageType> it(labels, r); !it.IsAtEnd(); ++it)
      {
      LabelType old = it.Get(), nl = old == 1 ? 0 : old;
      delta->Encode(nl - old);
      it.Set(nl);
      }
    delta->FinishEncoding();
    seg->StoreUndoPoint("Erase by hand", delta);
    seg->PixelsModified();
    }
    k = model->GetSelectedObject()->k;
    backend.calls.clear();
    model->Interact(Click(Vector3i(A[0], A[1], A[2] + 2)));
    check(model->GetSelectedObject()->k == k + 2, "the next interaction adds the edit as a step, then its own");
    check(!backend.calls.empty() && backend.calls.front().rfind("restore", 0) == 0,
          "and the server gets the edited mask (" + (backend.calls.empty() ? "" : backend.calls.front()) + ")");

    std::cout << "Lost sessions" << std::endl;
    backend.lose_session = true;
    backend.calls.clear();
    check(model->Interact(Click(Vector3i(A[0], A[1] + 4, A[2]))) == Model::APPLIED,
          "an interaction after the server ended the session still works");
    std::string calls;
    for(auto &c : backend.calls)
      calls += c + "; ";
    check(calls.find("session lost") != std::string::npos && calls.find("prepare (new session)") != std::string::npos &&
            calls.find("restore") != std::string::npos,
          "a new session was started and the state restored (" + calls + ")");

    std::cout << "Nothing to do" << std::endl;
    model->Deselect();
    size_t before = label_count(1);
    check(model->Interact(Click(Vector3i(10, 90, 10), false)) == Model::NOTHING && label_count(1) == before,
          "an exclude click with nothing selected does nothing");
    model->Interact(Click(Vector3i(A[0], A[1], A[2] + 2)));  // select A (its middle was erased)
    choices.answers = { std::nullopt };
    check(model->Interact(Click(Vector3i(10, 90, 10))) == Model::CANCELLED && label_count(1) == before,
          "cancelling the question does nothing");

    std::cout << "While the question is open" << std::endl;
    {
    const Vector3i   far_away(10, 90, 10);
    size_t           n_calls = backend.calls.size();
    UserRequestQueue *queue = gui->GetUserRequestQueue();
    auto unchanged = [&]() { return backend.calls.size() == n_calls && label_count(1) == before; };
    auto ask = [&]() { return model->Interact(Click(far_away)) == Model::WAITING; };
    choices.hold = true;
    int id_before = selected_id(), n_asked = choices.asked;

    Model::Interaction shown = Click(far_away);
    shown.drawing = Stroke(ref, far_away, 3).prompt.mask;
    check(model->Interact(shown) == Model::WAITING && model->IsInteractionInProgress() && unchanged(),
          "a prompt waits for the answer before the server is used");
    check(model->GetDrawingInProgress() != nullptr, "and what was drawn is shown");
    const auto *r = queue->GetCurrentRequest() ? std::get_if<AddOrNewObjectRequest>(queue->GetCurrentRequest()) : nullptr;
    check(r && r->interaction.prompt.point == far_away, "the view is told where it was made");
    check(model->Interact(Click(A)) == Model::NOTHING && choices.asked == n_asked + 1 && unchanged(),
          "another prompt is ignored meanwhile");
    choices.answers = { std::nullopt };
    choices.Reply();
    check(!model->IsInteractionInProgress() && !model->GetDrawingInProgress() && unchanged(), "cancel ends it");

    check(ask(), "asked again");
    model->Deselect();
    choices.Reply();
    check(unchanged() && !model->IsInteractionInProgress(), "the prompt is dropped if the object was deselected");
    model->Interact(Click(Vector3i(A[0], A[1], A[2] + 2)));
    check(selected_id() == id_before && ask(), "asked again");
    gs->SetDrawingColorLabel(2);
    choices.Reply();
    check(unchanged(), "or if there is another active label");
    gs->SetDrawingColorLabel(1);
    if(selected_id() != id_before)
      model->Interact(Click(Vector3i(A[0], A[1], A[2] + 2)));
    check(ask(), "asked again");
    seg->PixelsModified();
    choices.Reply();
    check(unchanged(), "or if the segmentation changed");

    check(ask(), "asked again");
    backend.on_interact = []() { throw IRISException("server failed"); };
    bool thrown = false;
    try { choices.Reply(); }
    catch(IRISException &) { thrown = true; }
    backend.on_interact = nullptr;
    check(thrown && label_count(1) == before && !model->IsInteractionInProgress(),
          "if the server fails after the answer, whoever answered hears about it");

    check(ask(), "asked again");
    queue->DropAll();
    check(!model->IsInteractionInProgress() && !queue->GetCurrentRequest(), "quitting drops the prompt");
    choices.hold = false;
    }

    std::cout << "The add modifier" << std::endl;
    // A scribble or lasso that touches no object, drawn with Shift held, adds
    // to the selected object without asking, just like a Shift-click
    int n_asked_before = choices.asked;
    Model::Interaction far_scribble = Stroke(ref, Vector3i(10, 90, 10), 3);
    far_scribble.add = true;
    Model::Interaction far_lasso = Stroke(ref, Vector3i(10, 95, 10), 3);
    far_lasso.prompt.type = AbstractDLSBackend::Prompt::LASSO;
    far_lasso.add = true;
    check(model->Interact(far_scribble) == Model::APPLIED && model->Interact(far_lasso) == Model::APPLIED &&
            choices.asked == n_asked_before,
          "a scribble and a lasso away from all objects, with the add modifier, don't ask (" +
            model->GetLastReason() + ")");
    check(selected_id() == idA && id_at(Vector3i(10, 90, 10)) == idA && id_at(Vector3i(10, 95, 10)) == idA,
          "and add to the selected object");

    // Paint one voxel by hand, with its own undo point
    auto paint_by_hand = [&](const Vector3i &p, LabelType l) {
      auto *labels = seg->GetModifiableImage();
      itk::Index<3> idx = to_itkIndex(p);
      auto *delta = new LabelImageWrapper::UndoManagerDelta();
      delta->SetRegion(itk::ImageRegion<3>(idx, {{ 1, 1, 1 }}));
      delta->Encode(l - labels->GetPixel(idx));
      delta->FinishEncoding();
      labels->SetPixel(idx, l);
      seg->StoreUndoPoint("Paint by hand", delta);
      seg->PixelsModified();
    };

    std::cout << "Giving voxels back" << std::endl;
    {
    auto stroke_at = [&](const Vector3i &p, bool fg) {
      Model::Interaction it = Stroke(ref, p, 1);
      it.prompt.foreground = fg;
      return it;
    };

    // An object of label 3, next to a voxel W of label 4 that it covers and
    // uncovers
    Vector3i G(60, 20, 10), W(66, 20, 10);
    paint_by_hand(W, 4);
    gs->SetDrawingColorLabel(3);
    model->Deselect();
    model->Interact(Click(G));
    choices.answers.clear();
    model->Interact(stroke_at(W, true));
    check(label_at(W) == 3, "an object covers a voxel of label 4");
    model->Interact(stroke_at(W, false));
    check(label_at(W) == 4 && id_at(W) == 0, "and uncovers it, back to label 4");

    paint_by_hand(W, 0);
    model->Interact(stroke_at(W, true));
    model->Interact(stroke_at(W, false));
    check(label_at(W) == 0, "erased by hand and covered again, it is uncovered clear");

    // Undo back to where the object covered the voxel of label 4: uncovering
    // it now goes by that step, not by the later ones that were undone
    for(int i = 0; i < 4; i++)
      driver->Undo();
    check(label_at(W) == 3 && model->GetSelectedObject()->k == 2, "after undoing back to the step that covered it");
    model->Interact(stroke_at(W, false));
    check(label_at(W) == 4, "it is uncovered, back to label 4");

    // Undo the step that covered it, erase it, and cover it again: it is
    // uncovered clear
    driver->Undo();
    driver->Undo();
    check(label_at(W) == 4 && model->GetSelectedObject()->k == 1, "after undoing the step that covered it");
    paint_by_hand(W, 0);
    model->Interact(stroke_at(W, true));
    model->Interact(stroke_at(W, false));
    check(label_at(W) == 0, "erased by hand and covered again, it is uncovered clear");
    }

    std::cout << "The paint over rule" << std::endl;
    {
    // The rule itself, in each of its modes. Label 6 is hidden in all
    // windows, so painting over visible labels leaves it alone, like clear
    ColorLabelTable *table = seg->GetDisplayMapping()->GetLabelColorTable();
    auto set_hidden = [&](LabelType l, bool hidden) {
      ColorLabel cl = table->GetColorLabel(l);
      cl.SetVisible(!hidden);
      table->SetColorLabel(l, cl);
    };
    set_hidden(6, true);
    DrawOverFilter all(PAINT_OVER_ALL, 0), one(PAINT_OVER_ONE, 4), visible(PAINT_OVER_VISIBLE, 0);
    PaintOverRule r_all(all, table), r_one(one, table), r_visible(visible, table), r_no_table(visible, nullptr);
    check(r_all.CanPaintOver(0) && r_all.CanPaintOver(4) && r_all.CanPaintOver(6) &&
            r_one.CanPaintOver(4) && !r_one.CanPaintOver(0) && !r_one.CanPaintOver(6) &&
            r_visible.CanPaintOver(4) && r_visible.CanPaintOver(1000) && !r_visible.CanPaintOver(0) &&
            !r_visible.CanPaintOver(6) && r_no_table.CanPaintOver(6) && !r_no_table.CanPaintOver(0),
          "painting over all, one label and visible labels allows the right labels, and hidden ones aren't visible");

    // The other drawing tools paint through SegmentationUpdateIterator. Over
    // visible labels, it paints a voxel of label 4 and leaves one of the
    // hidden label 6 and a clear one alone
    {
    Vector3i P4(40, 20, 50), P6(41, 20, 50), P0(42, 20, 50);
    paint_by_hand(P4, 4);
    paint_by_hand(P6, 6);
    itk::ImageRegion<3> row(to_itkIndex(P4), {{ 3, 1, 1 }});
    SegmentationUpdateIterator itp(seg, row, 8, visible);
    for(; !itp.IsAtEnd(); ++itp)
      itp.PaintAsForeground();
    itp.Finalize("Paint over visible labels");
    check(label_at(P4) == 8 && label_at(P6) == 6 && label_at(P0) == 0,
          "painting over visible labels skips the hidden label and clear");
    }

    // The AI brush follows it: painting over label 4 only, a click takes the
    // voxel of label 4 next to it, and not the one of label 6 or clear ones
    Vector3i H(30, 80, 50), H4(31, 80, 50), H6(29, 80, 50);
    paint_by_hand(H4, 4);
    paint_by_hand(H6, 6);
    gs->SetDrawingColorLabel(7);
    gs->SetDrawOverFilter(one);
    model->Deselect();
    model->Interact(Click(H));
    check(label_at(H4) == 7 && label_at(H6) == 6 && label_at(H) == 0 && label_count(7) == 1,
          "the AI brush only takes the voxels the rule allows (" + model->GetLastReason() + ")");

    // While the server works, what was drawn is shown the way it would look
    // painted: a stroke over a voxel of label 4, a clear one and one of label
    // 6 only shows the voxel of label 4
    Vector3i J6(29, 85, 50), J4(31, 85, 50);
    paint_by_hand(J4, 4);
    paint_by_hand(J6, 6);
    Model::Interaction over = Stroke(ref, J6, 3);
    over.drawing = over.prompt.mask;
    DLSMask shown;
    backend.on_interact = [&]() {
      const DLSMask *d = model->GetDrawingInProgress();
      shown = d ? *d : DLSMask();
    };
    model->Interact(over);
    backend.on_interact = nullptr;
    check(shown.GetCount() == 1 && shown.Contains(to_itkIndex(J4)) && !model->GetDrawingInProgress(),
          "while the server works, only the voxels the stroke would paint are shown");

    // Painting over visible labels, the AI brush takes the voxel of label 4
    // next to the click, and not the one of the hidden label 6 or clear ones
    Vector3i K(30, 90, 50), K4(31, 90, 50), K6(29, 90, 50);
    paint_by_hand(K4, 4);
    paint_by_hand(K6, 6);
    size_t n7 = label_count(7);
    gs->SetDrawOverFilter(visible);
    model->Deselect();
    model->Interact(Click(K));
    check(label_at(K4) == 7 && label_at(K6) == 6 && label_at(K) == 0 && label_count(7) == n7 + 1,
          "over visible labels, the AI brush leaves the hidden label alone (" + model->GetLastReason() + ")");
    set_hidden(6, false);
    gs->SetDrawOverFilter(all);
    }

    std::cout << "Loading a segmentation" << std::endl;
    // The views hear about the new segmentation when it is loaded. Forgetting
    // the objects happens later, when the views ask what to draw, and must not
    // fire events then
    int n_selection_events = 0;
    model->AddObserver(Model::SelectionChangeEvent(), [&](const itk::EventObject &) { n_selection_events++; });
    check(model->GetSelectedObject() != nullptr, "before loading, an object is selected");
    driver->OpenImage((datadir + "/MRIcrop-seg.gipl.gz").c_str(), LABEL_ROLE, wl);
    check(n_selection_events > 0, "loading a segmentation tells the views the selection may have changed");
    seg = driver->GetSelectedSegmentationLayer();
    Vector3i labeled(-1, -1, -1);
    itk::ImageRegionConstIteratorWithIndex<LabelImageWrapper::ImageType> itl(seg->GetImage(), seg->GetImage()->GetBufferedRegion());
    for(; !itl.IsAtEnd() && labeled[0] < 0; ++itl)
      if(itl.Get())
        labeled = Vector3i(itl.GetIndex()[0], itl.GetIndex()[1], itl.GetIndex()[2]);
    n_selection_events = 0;
    model->GetSelectedMask();
    const Model::Region *r = model->GetSelectableAt(labeled, true);
    check(n_selection_events == 0, "asking what to draw fires no events, though it forgets the objects");
    check(selected_id() == 0 && r && r->object_id == 0 && r->mask.GetCount() > 0,
          "after loading, the objects are forgotten, and its labels select as regions (" +
            std::to_string(r ? r->mask.GetCount() : 0) + " voxels)");

    // The region is filled a row piece at a time; it should be the same as a
    // plain flood fill, voxel by voxel, for every label
    {
    auto *li = seg->GetImage();
    DLSMask::RegionType full = li->GetBufferedRegion();
    std::map<LabelType, itk::Index<3>> first;
    for(itk::ImageRegionConstIteratorWithIndex<LabelImageWrapper::ImageType> itf(li, full); !itf.IsAtEnd(); ++itf)
      if(itf.Get() && !first.count(itf.Get()))
        first[itf.Get()] = itf.GetIndex();
    bool same = !first.empty();
    for(auto [l, seed] : first)
      {
      std::vector<bool> seen(full.GetNumberOfPixels(), false);
      std::vector<itk::Index<3>> stack = { seed }, voxels;
      seen[DLSMask::Offset(full, seed)] = true;
      while(!stack.empty())
        {
        itk::Index<3> v = stack.back();
        stack.pop_back();
        voxels.push_back(v);
        for(unsigned int d = 0; d < 3; d++)
          for(int step : { -1, 1 })
            {
            itk::Index<3> n = v;
            n[d] += step;
            if(full.IsInside(n) && !seen[DLSMask::Offset(full, n)] && li->GetPixel(n) == l)
              {
              seen[DLSMask::Offset(full, n)] = true;
              stack.push_back(n);
              }
            }
        }
      std::sort(voxels.begin(), voxels.end(), [&](const auto &a, const auto &b) {
        return DLSMask::Offset(full, a) < DLSMask::Offset(full, b);
      });
      DLSMask expected(full);
      for(const auto &v : voxels)
        expected.Append(v);
      const Model::Region *rl = model->GetSelectableAt(Vector3i(seed[0], seed[1], seed[2]), true);
      same = same && rl && rl->mask == expected;
      }
    check(same, "the region of each label (" + std::to_string(first.size()) +
                  ") is the same as a flood fill voxel by voxel");
    }

    std::cout << "Without objects" << std::endl;
    {
    check(gui->GetDLSInteractionModel("nnInteractive") != gui->GetDLSObjectInteractionModel(),
          "a model the server doesn't list as able to restore its state gets the simple model");

    gs->SetDrawingColorLabel(5);
    backend.SetReference(seg->GetImage());
    SmartPtr<DLSSimpleInteractionModel> simple = DLSSimpleInteractionModel::New();
    simple->SetParentModel(gui);
    simple->SetBackend(&backend);
    check(!simple->UsesObjects(), "the simple model doesn't use objects");

    // The server's result replaces the voxels of the active label, so what
    // there was of label 5 goes, and comes back with undo
    Vector3i D(60, 15, 50);
    size_t before = label_count(5);
    backend.calls.clear();
    DLSInteractionModel::Interaction it = Click(D);
    it.model_id = "SAM2";
    check(simple->Interact(it) == DLSInteractionModel::APPLIED && label_at(D) == 5 && backend.context == "SAM2" &&
            backend.calls == std::vector<std::string>({ "prepare (new session)", "point +" }),
          "a click goes to the backend with its model, and the result is applied");
    size_t ball = label_count(5);
    check(ball == 123, "the result replaces the voxels of the active label (" + std::to_string(before) + " before, " +
                         std::to_string(ball) + " after)");
    driver->Undo();
    check(label_count(5) == before, "undo takes it back");

    // A scribble adds to what the server has, which is still the ball
    DLSInteractionModel::Interaction stroke = Stroke(seg->GetImage(), D, 7);
    check(simple->Interact(stroke) == DLSInteractionModel::APPLIED && label_count(5) == ball + 3 &&
            label_at(D + Vector3i(6, 0, 0)) == 5 && backend.calls.back() == "stroke +",
          "a scribble goes to the backend, and the result has the click and the scribble");

    // With another label, the server starts over, and the first label is left
    // as it is, except where the new result paints over it
    gs->SetDrawingColorLabel(6);
    Vector3i E(60, 40, 50);
    size_t n_calls = backend.calls.size(), six_before = label_count(6);
    check(simple->Interact(Click(E)) == DLSInteractionModel::APPLIED &&
            backend.calls.size() == n_calls + 2 && backend.calls[n_calls] == "reset" &&
            label_count(6) == ball && label_count(5) == ball + 3,
          "a prompt with another label starts over on the server (" + std::to_string(six_before) +
            " voxels of the label before)");
    gs->SetDrawingColorLabel(5);

    // The brush and the lasso make their prompt from the voxels they went
    // over, in any order and some more than once
    auto region = seg->GetImage()->GetBufferedRegion();
    auto voxel = [&](int dx, int dy) { return to_itkIndex(Vector3i(D[0] + dx, D[1] + dy, D[2])); };
    DLSMask went_over = DLSMask::FromVoxels(region, { voxel(2, 1), voxel(0, 0), voxel(1, 0),
                                                      voxel(2, 1), voxel(0, 0), voxel(3, 0) });
    DLSMask in_order(region);
    in_order.AppendRun(voxel(0, 0), 2);
    in_order.Append(voxel(3, 0));
    in_order.Append(voxel(2, 1));
    check(went_over.GetCount() == 4 && went_over == in_order && !went_over.Contains(voxel(2, 0)),
          "a mask from the voxels a stroke went over has each of them once, in runs");
    }

    std::cout << "The drawing tools in AI mode" << std::endl;
    {
    // The AI brush and lasso don't paint what is drawn, since the deep
    // learning model's result is what gets painted. There is no server here,
    // so the brush gets the simple model (see GetDLSInteractionModel), which
    // we give the fake server. The slice views need to know their size
    SmartPtr<DummyViewportReporter> reporter = DummyViewportReporter::New();
    for(unsigned int i = 0; i < 3; i++)
      {
      gui->GetSliceModel(i)->SetSizeReporter(reporter);
      gui->GetSliceModel(i)->Update();
      }
    gui->GetSliceCoordinator()->Update();
    gui->GetSliceCoordinator()->ResetViewToFitInAllWindows();
    DLSInteractionModel *simple = gui->GetDLSSimpleInteractionModel();
    simple->SetBackend(&backend);
    backend.SetReference(seg->GetImage());

    gs->SetToolbarMode(PAINTBRUSH_MODE);
    PaintbrushSettings pbs = gs->GetPaintbrushSettings();
    pbs.smart_mode = PAINTBRUSH_DLS;
    gs->SetPaintbrushSettings(pbs);
    gs->SetDrawingColorLabel(9);
    gs->SetDrawOverFilter(DrawOverFilter(PAINT_OVER_ALL, 0));
    check(gui->GetActiveDLSInteractionModel() == simple, "the brush in AI mode works with the simple model");

    // A stroke of a few voxels in the first slice view, from the cursor
    GenericSliceModel *sm = gui->GetSliceModel(0);
    PaintbrushModel *brush = gui->GetPaintbrushModel(0);
    Vector3d p0 = sm->MapImageToSlice(to_double(driver->GetCursorPosition()) + Vector3d(0.5));
    Vector3d p1 = p0 + Vector3d(5, 0, 0);
    size_t n_commits = seg->GetUndoManager()->GetNumberOfCommits();
    brush->ProcessPushEvent(p0, Vector2ui(0, 0), false);
    brush->ProcessDragEvent(p1, p0, 5, false);
    const DLSMask *shown = simple->GetDrawingInProgress();
    check(label_count(9) == 0 && seg->GetUndoManager()->GetNumberOfCommits() == n_commits &&
            shown && shown->GetCount() > 1,
          "while a stroke is drawn, nothing is painted and no undo point is made, but the stroke is shown (" +
            std::to_string(shown ? shown->GetCount() : 0) + " voxels)");

    // Letting go sends the prompt. The fake server paints its result, which
    // is the only undo point
    brush->ProcessDragEvent(p1, p0, 0, true);
    check(label_count(9) > 0 && seg->GetUndoManager()->GetNumberOfCommits() == n_commits + 1 &&
            !simple->GetDrawingInProgress(),
          "letting go paints the result, with one undo point (" + backend.calls.back() + ", " +
            std::to_string(label_count(9)) + " voxels)");
    driver->Undo();
    check(label_count(9) == 0, "and undo takes it back");

    // The AI lasso isn't painted either. With no server there is no model for
    // it, so it is refused with a warning, and nothing is painted
    gs->SetToolbarMode(POLYGON_DRAWING_MODE);
    gui->GetPolygonSettingsModel()->SetDeepLearningMode(true);
    PolygonDrawingModel *polygon = gui->GetPolygonDrawingModel(0);
    n_commits = seg->GetUndoManager()->GetNumberOfCommits();
    polygon->ProcessPushEvent(p0[0], p0[1], false);
    polygon->ProcessPushEvent(p0[0] + 8, p0[1], false);
    polygon->ProcessPushEvent(p0[0] + 8, p0[1] + 8, false);
    polygon->ProcessPushEvent(p0[0], p0[1] + 8, false);
    polygon->ClosePolygon();
    std::vector<IRISWarning> warnings;
    polygon->AcceptPolygon(warnings);
    check(label_count(9) == 0 && seg->GetUndoManager()->GetNumberOfCommits() == n_commits && warnings.size() == 1,
          "an AI lasso with no model to send it to paints nothing (" +
            std::string(warnings.empty() ? "no warning" : warnings[0].what()) + ")");

    gui->GetPolygonSettingsModel()->SetDeepLearningMode(false);
    gs->SetToolbarMode(CROSSHAIRS_MODE);

    // The renderer reads the voxels of a mask in the slice shown from its
    // runs. It should find the same voxels as mapping each pixel of the slice
    // to the image and looking it up in the mask, which it used to do. The
    // mask is all the labels of the loaded segmentation, and the cursor is in
    // the middle of it
    DLSMask all_labels = DLSMask::FromRLE(seg->GetImage());
    all_labels.GetRLEImage();  // made once here, rather than in the first timing
    auto bb = all_labels.GetBoundingBox();
    Vector3i middle;
    for(unsigned int d = 0; d < 3; d++)
      middle[d] = (int) (bb.GetIndex(d) + bb.GetSize(d) / 2);
    driver->SetCursorPosition(middle);
    bool same_cuts = true;
    std::string sizes;
    for(unsigned int i = 0; i < 3; i++)
      {
      GenericSliceModel *view = gui->GetSliceModel(i);
      DLSObjectRenderer::SliceCut cut;
      auto t0 = std::chrono::steady_clock::now();
      DLSObjectRenderer::ComputeCut(all_labels, view, cut);
      auto t1 = std::chrono::steady_clock::now();
      std::set<std::pair<int, int>> from_runs, by_pixel;
      for(const auto &r : cut.rects)
        for(int k = 0; k < (int) r[2]; k++)
          from_runs.insert({ (int) r[0] + k, (int) r[1] });

      // The old way, pixel by pixel over the mask's box in the slice
      const ImageCoordinateTransform *i2d = view->GetImageToDisplayTransform();
      const ImageCoordinateTransform *d2i = view->GetDisplayToImageTransform();
      int slice = (int) std::floor(view->GetCursorPositionInSliceCoordinates()[2]);
      Vector3d c0 = i2d->TransformPoint(to_double(bb.GetIndex()));
      Vector3d c1 = i2d->TransformPoint(to_double(bb.GetIndex()) + to_double(bb.GetSize()));
      int lo[2], hi[2];
      for(unsigned int d = 0; d < 2; d++)
        {
        lo[d] = (int) std::floor(std::min(c0[d], c1[d]) + 0.5);
        hi[d] = (int) std::floor(std::max(c0[d], c1[d]) + 0.5);
        }
      for(int v = lo[1]; v < hi[1]; v++)
        for(int u = lo[0]; u < hi[0]; u++)
          {
          Vector3d p = d2i->TransformPoint(Vector3d(u + 0.5, v + 0.5, slice + 0.5));
          itk::Index<3> idx = {{ (itk::IndexValueType) std::floor(p[0]), (itk::IndexValueType) std::floor(p[1]),
                                 (itk::IndexValueType) std::floor(p[2]) }};
          if(all_labels.Contains(idx))
            by_pixel.insert({ u, v });
          }
      auto t2 = std::chrono::steady_clock::now();
      same_cuts = same_cuts && !by_pixel.empty() && from_runs == by_pixel;
      auto us = [](auto a, auto b) { return std::to_string(std::chrono::duration_cast<std::chrono::microseconds>(b - a).count()); };
      sizes += " view " + std::to_string(i) + ": " + std::to_string(by_pixel.size()) + " voxels, " +
               us(t0, t1) + " us from runs, " + us(t1, t2) + " us pixel by pixel;";
      }
    check(same_cuts, "the voxels of a mask in the slice shown are the same as found pixel by pixel in each view (" +
                       sizes + ")");

    // How long each mouse event of a long AI brush stroke takes, with the cut
    // of the stroke worked out as the view it is drawn in would draw it. The
    // other views don't show it
    gs->SetToolbarMode(PAINTBRUSH_MODE);
    Vector3d q = sm->MapImageToSlice(to_double(driver->GetCursorPosition()) + Vector3d(0.5)), q_last = q;
    brush->ProcessPushEvent(q, Vector2ui(0, 0), false);
    double ms_model = 0, ms_cuts = 0;
    int n_events = 400;
    for(int e = 1; e <= n_events; e++)
      {
      q_last = q;
      q = sm->MapImageToSlice(to_double(driver->GetCursorPosition()) + Vector3d(0.5)) +
          Vector3d(20 * std::cos(e * 0.05), 15 * std::sin(e * 0.08), 0);
      auto t0 = std::chrono::steady_clock::now();
      brush->ProcessDragEvent(q, q_last, (q - q_last).magnitude(), false);
      auto t1 = std::chrono::steady_clock::now();
      if(const DLSMask *d = simple->GetDrawingInProgress())
        {
        DLSObjectRenderer::SliceCut cut;
        DLSObjectRenderer::ComputeCut(*d, gui->GetSliceModel(simple->GetDrawingView()), cut);
        }
      auto t2 = std::chrono::steady_clock::now();
      ms_model += std::chrono::duration<double, std::milli>(t1 - t0).count();
      ms_cuts += std::chrono::duration<double, std::milli>(t2 - t1).count();
      }
    const DLSMask *long_stroke = simple->GetDrawingInProgress();
    std::cout << "  A stroke of " << (long_stroke ? long_stroke->GetCount() : 0) << " voxels over " << n_events
              << " mouse events: " << ms_model / n_events << " ms per event in the brush, "
              << ms_cuts / n_events << " ms per event for the cut in its view" << std::endl;
    brush->ProcessDragEvent(q, q, 0, true);
    driver->Undo();
    gs->SetToolbarMode(CROSSHAIRS_MODE);
    }

    std::cout << "Results over other labels" << std::endl;
    {
    // A series of results for one object, made of random balls, which grow
    // over the other labels of the loaded segmentation and shrink back. The
    // checksums of the labels and object ids after each step are printed, so
    // that different ways of applying the results can be compared. Undoing all
    // the steps should give back the segmentation we started with, and redoing
    // them the last one
    auto full = seg->GetImage()->GetBufferedRegion();
    auto checksum = [&]() {
      unsigned long long h = 1469598103934665603ULL;
      auto *ids = seg->GetObjectIdImage();
      itk::ImageRegionConstIterator<LabelImageWrapper::ImageType> itl(seg->GetImage(), full);
      for(size_t i = 0; !itl.IsAtEnd(); ++itl, ++i)
        {
        unsigned long long o = ids ? ids->GetPixel(itl.GetIndex()) : 0;
        h = (h ^ (itl.Get() * 1000003ULL + o)) * 1099511628211ULL;
        }
      return h;
    };
    std::vector<LabelType> start_labels;
    for(itk::ImageRegionConstIterator<LabelImageWrapper::ImageType> it(seg->GetImage(), full); !it.IsAtEnd(); ++it)
      start_labels.push_back(it.Get());

    gs->SetDrawOverFilter(DrawOverFilter(PAINT_OVER_ALL, 0));
    gs->SetDrawingColorLabel(11);
    model->Deselect();
    std::mt19937 rng(42);
    Vector3i center(full.GetIndex(0) + full.GetSize(0) / 2, full.GetIndex(1) + full.GetSize(1) / 2,
                    full.GetIndex(2) + full.GetSize(2) / 2);
    std::string sums;
    double ms = 0;
    int n_steps = 12;
    for(int s = 0; s < n_steps; s++)
      {
      SmartPtr<MaskImage> blob = MaskImage::New();
      blob->CopyInformation(seg->GetImage());
      blob->SetRegions(full);
      blob->Allocate();
      blob->FillBuffer(0);
      int n_balls = 1 + rng() % 4;
      for(int b = 0; b < n_balls; b++)
        {
        Vector3i c(center[0] + (int) (rng() % 21) - 10, center[1] + (int) (rng() % 21) - 10,
                   center[2] + (int) (rng() % 11) - 5);
        int r = 3 + rng() % 10;
        for(itk::ImageRegionIteratorWithIndex<MaskImage> it(blob, full); !it.IsAtEnd(); ++it)
          {
          auto idx = it.GetIndex();
          int dx = idx[0] - c[0], dy = idx[1] - c[1], dz = idx[2] - c[2];
          if(dx * dx + dy * dy + dz * dz <= r * r)
            it.Set(1);
          }
        }
      backend.next_result = blob;
      Model::Interaction it = Click(center);
      it.add = true;
      auto t0 = std::chrono::steady_clock::now();
      model->Interact(it);
      ms += std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - t0).count();
      sums += " " + std::to_string(checksum() % 100000);
      }
    std::cout << "  checksums after each step:" << sums << " (" << ms / n_steps << " ms per step)" << std::endl;

    // One large result, a ball of radius 30 that covers most labels, and then
    // a small one, so that the object gives most of its voxels back. The time
    // of the server (which makes its mask from a full image) is not counted
    double ms_server = 0;
    backend.on_interact = [&]() {};
    for(int r : { 30, 4 })
      {
      SmartPtr<MaskImage> blob = MaskImage::New();
      blob->CopyInformation(seg->GetImage());
      blob->SetRegions(full);
      blob->Allocate();
      blob->FillBuffer(0);
      for(itk::ImageRegionIteratorWithIndex<MaskImage> it(blob, full); !it.IsAtEnd(); ++it)
        {
        auto idx = it.GetIndex();
        int dx = idx[0] - center[0], dy = idx[1] - center[1], dz = idx[2] - center[2];
        if(dx * dx + dy * dy + dz * dz <= r * r)
          it.Set(1);
        }
      auto ts = std::chrono::steady_clock::now();
      DLSMask::FromImage(blob);
      ms_server = std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - ts).count();
      backend.next_result = blob;
      Model::Interaction it = Click(center);
      it.add = true;
      auto t0 = std::chrono::steady_clock::now();
      model->Interact(it);
      double ms_step = std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - t0).count();
      std::cout << "  a ball of radius " << r << ": " << ms_step - ms_server << " ms, not counting the server ("
                << label_count(11) << " voxels of the object's label, checksum " << checksum() % 100000 << ")"
                << std::endl;
      n_steps++;
      }
    backend.on_interact = nullptr;

    unsigned long long final_sum = checksum();
    for(int s = 0; s < n_steps; s++)
      driver->Undo();
    std::vector<LabelType> undone_labels;
    for(itk::ImageRegionConstIterator<LabelImageWrapper::ImageType> it(seg->GetImage(), full); !it.IsAtEnd(); ++it)
      undone_labels.push_back(it.Get());
    check(undone_labels == start_labels, "undoing all the steps gives back the segmentation");
    for(int s = 0; s < n_steps; s++)
      driver->Redo();
    check(checksum() == final_sum, "and redoing them gives the last one");
    }

    std::cout << "The real backend" << std::endl;
    {
    // DeepLearningSegmentationModel used to hold on to the image it was last
    // asked to segment, which kept the image in memory after it was unloaded.
    // There is no server here, so the interaction fails when it asks for the
    // deep learning model, and after that nothing should hold on to the image.
    // The click is on a clear voxel, so that it goes to the server rather than
    // selecting something
    ImageWrapperBase *main = driver->GetCurrentImageData()->GetMain();
    Vector3i clear(-1, -1, -1);
    itk::ImageRegionConstIteratorWithIndex<LabelImageWrapper::ImageType> itc(seg->GetImage(), seg->GetImage()->GetBufferedRegion());
    for(; !itc.IsAtEnd() && clear[0] < 0; ++itc)
      if(itc.Get() == 0)
        clear = Vector3i(itc.GetIndex()[0], itc.GetIndex()[1], itc.GetIndex()[2]);

    int refs = main->GetReferenceCount();
    DLSInteractionModel::Interaction it = Click(clear);
    it.model_id = "no such model";
    it.layer = main;
    bool failed = false;
    try
      {
      gui->GetDLSObjectInteractionModel()->Interact(it);
      }
    catch(IRISException &)
      {
      failed = true;
      }
    check(failed && main->GetReferenceCount() == refs,
          "an interaction keeps no reference to the image it segments (" +
            std::to_string(main->GetReferenceCount() - refs) + " more)");
    }

    std::cout << "Regions that are never worked on" << std::endl;
    {
    // A voxel in each of three labels of the loaded segmentation
    std::vector<Vector3i> seeds;
    std::set<LabelType> labels_seen;
    itk::ImageRegionConstIteratorWithIndex<LabelImageWrapper::ImageType> its(seg->GetImage(), seg->GetImage()->GetBufferedRegion());
    for(; !its.IsAtEnd() && seeds.size() < 3; ++its)
      if(its.Get() && !labels_seen.count(its.Get()))
        {
        labels_seen.insert(its.Get());
        seeds.push_back(Vector3i(its.GetIndex()[0], its.GetIndex()[1], its.GetIndex()[2]));
        }
    auto pick_at = [&](const Vector3i &p) {
      model->Pick(p);
      return selected_id();
    };

    // Each pick makes an object, and the ones before it were never worked on.
    // They are dropped as other objects are made, so they don't pile up
    int a = pick_at(seeds[0]);
    int b = pick_at(seeds[1]);
    int c = pick_at(seeds[2]);
    check(a && b && c && a != b && b != c, "picking three regions selects three objects");
    check(!model->GetObject(a) && !model->GetObject(b) && model->GetObject(c),
          "the first two, never worked on, are dropped");

    // Work on the first region, then undo that. The object has no steps in
    // effect again, but redo can still bring it back, so it is kept
    a = pick_at(seeds[0]);
    LabelType label_a = gs->GetDrawingColorLabel();
    model->Interact(Click(seeds[0]));
    check(selected_id() == a && model->GetObject(a)->k == 1, "a click in the first region works on its object");
    driver->Undo();
    check(selected_id() == a && model->GetObject(a)->k == 0, "undo takes that back, and the object stays selected");
    pick_at(seeds[1]);
    pick_at(seeds[2]);
    check(model->GetObject(a) != nullptr, "the object is kept while redo refers to it");
    driver->Redo();
    check(selected_id() == a && model->GetObject(a)->k == 1 && gs->GetDrawingColorLabel() == label_a,
          "and redo selects it again, with its label");

    // The object's voxels are read from the runs of the labels and the object
    // ids. They should be the voxels with its id and its label, found voxel by
    // voxel
    seg->GetModifiableImage()->Modified();  // so that they are found again
    auto t0 = std::chrono::steady_clock::now();
    DLSMask voxels = *model->GetSelectedMask();
    auto t1 = std::chrono::steady_clock::now();
    DLSMask expected(seg->GetImage()->GetBufferedRegion());
    itk::ImageRegionConstIteratorWithIndex<LabelImageWrapper::ImageType> itl(seg->GetImage(), seg->GetImage()->GetBufferedRegion());
    itk::ImageRegionConstIterator<LabelImageWrapper::ObjectIdImageType> ito(seg->GetObjectIdImage(), seg->GetImage()->GetBufferedRegion());
    for(; !itl.IsAtEnd(); ++itl, ++ito)
      if(itl.Get() == label_a && ito.Get() == (LabelImageWrapper::ObjectIdType) a)
        expected.Append(itl.GetIndex());
    auto t2 = std::chrono::steady_clock::now();
    auto us = [](auto x, auto y) { return std::to_string(std::chrono::duration_cast<std::chrono::microseconds>(y - x).count()); };
    check(voxels.GetCount() > 0 && voxels == expected,
          "the object's voxels are the same as found voxel by voxel (" + std::to_string(voxels.GetCount()) +
            " voxels, " + us(t0, t1) + " us from runs, " + us(t1, t2) + " us voxel by voxel over the image)");
    }

    std::cout << "Going to another time point and back" << std::endl;
    {
    // A 4D image (38 x 35 x 38 x 11) with a blank segmentation
    driver->OpenImage((datadir + "/img4d_11f.nii.gz").c_str(), MAIN_ROLE, wl);
    seg = driver->GetSelectedSegmentationLayer();
    backend.SetReference(seg->GetImage());
    gs->SetDrawingColorLabel(1);
    check(driver->GetNumberOfTimePoints() == 11 && label_count(1) == 0, "a 4D image with a blank segmentation");

    // An object at the first time point: a ball around P
    Vector3i P(19, 17, 19), Q(23, 17, 19);
    model->Interact(Click(P));
    size_t n_ball = model->GetSelectedMask() ? model->GetSelectedMask()->GetCount() : 0;
    check(selected_id() != 0 && n_ball > 1 && label_count(1) == n_ball,
          "a click makes an object (" + std::to_string(n_ball) + " voxels)");

    // The objects are forgotten at another time point, and the segmentation
    // there is blank
    driver->SetCursorTimePoint(1);
    seg = driver->GetSelectedSegmentationLayer();
    check(selected_id() == 0 && label_count(1) == 0, "at another time point, nothing is selected");

    // Back at the first time point, the object's voxels are still there, and a
    // click on them should select all of them
    driver->SetCursorTimePoint(0);
    seg = driver->GetSelectedSegmentationLayer();
    check(selected_id() == 0 && label_count(1) == n_ball, "back at the first time point, the voxels are still there");
    const Model::Region *r = model->GetSelectableAt(P, false);
    size_t n_region = r ? r->mask.GetCount() : 0;
    check(n_region == n_ball, "a click on the old object would select all of it (" + std::to_string(n_region) +
                                " of " + std::to_string(n_ball) + " voxels)");

    // And the old object can be worked on again: a click selects it, and a
    // click next to it with the add modifier makes it larger, as one object
    model->Interact(Click(P));
    check(selected_id() != 0, "a click selects it (" + model->GetLastReason() + ")");
    Model::Interaction add = Click(Q);
    add.add = true;
    model->Interact(add);
    size_t n_sel = model->GetSelectedMask() ? model->GetSelectedMask()->GetCount() : 0;
    check(label_count(1) > n_ball && n_sel == label_count(1),
          "and a click next to it adds to it (" + model->GetLastReason() + "; the selected object has " +
            std::to_string(n_sel) + " of " + std::to_string(label_count(1)) + " voxels of the label)");

    // Part of the object is painted over with another label by hand. Those
    // voxels still have the object's id, but they no longer belong to it, so a
    // click on them selects all of them, as a region
    itk::ImageRegion<3> patch({{ P[0] - 1, P[1] - 1, P[2] }}, {{ 3, 3, 1 }});
    for(itk::ImageRegionIterator<LabelImageWrapper::ImageType> it(seg->GetModifiableImage(), patch); !it.IsAtEnd(); ++it)
      it.Set(2);
    seg->PixelsModified();
    gs->SetDrawingColorLabel(2);
    r = model->GetSelectableAt(P, false);
    n_region = r ? r->mask.GetCount() : 0;
    check(n_region == 9 && r->object_id == 0,
          "a click on voxels painted over the object selects all of them (" + std::to_string(n_region) + " of 9)");

    // Working on them makes them an object of their own
    model->Interact(Click(P));
    Model::Interaction add2 = Click(P);
    model->Interact(add2);
    n_sel = model->GetSelectedMask() ? model->GetSelectedMask()->GetCount() : 0;
    check(selected_id() != 0 && n_sel >= 9 && n_sel == label_count(2),
          "and a click in them works on them as an object (" + model->GetLastReason() + "; " +
            std::to_string(n_sel) + " of " + std::to_string(label_count(2)) + " voxels of the label)");

    // The object ids go when the objects are forgotten, and undoing a step of
    // a forgotten object then only changes the labels
    size_t n_before_undo = label_count(2);
    driver->SetCursorTimePoint(1);
    seg = driver->GetSelectedSegmentationLayer();
    check(selected_id() == 0 && !seg->HasObjectIds(), "forgetting the objects drops their ids");
    driver->SetCursorTimePoint(0);
    seg = driver->GetSelectedSegmentationLayer();
    driver->Undo();
    check(selected_id() == 0 && !seg->HasObjectIds() && label_count(2) < n_before_undo,
          "undoing a step of a forgotten object changes the labels and nothing else (" +
            std::to_string(n_before_undo) + " -> " + std::to_string(label_count(2)) + " voxels)");
    driver->Redo();
    check(selected_id() == 0 && !seg->HasObjectIds() && label_count(2) == n_before_undo, "and so does redoing it");
    gs->SetDrawingColorLabel(1);
    }

    std::cout << "Model information cards" << std::endl;
    {
    // What a server sends: a model with a full card, one with a partial card
    // (and a field that is not text), and one with no card at all, as servers
    // before itksnap-dls 0.1.8 send
    std::string json = R"({"models": [
      {"id": "SAM2", "channels": [1, 3], "dimensions": 2, "interactions": ["point"], "restore_state": false,
       "info": {"name": "SAM 2", "version": 21}},
      {"id": "nnInteractive", "channels": [1], "dimensions": 3,
       "interactions": ["point", "box", "scribble", "lasso"], "restore_state": true,
       "info": {"name": "nnInteractive", "version": "v2.0", "url": "https://github.com/MIC-DKFZ/nnInteractive",
                "citation": "Isensee, F., Kr\u00e4mer, L. (2025). nnInteractive.", "license": "CC BY-NC-SA 4.0"}},
      {"id": "Old", "channels": [1], "dimensions": 3, "interactions": ["point"]}]})";
    auto models = DeepLearningSegmentationModel::ParseRemotePipelines(json);
    auto &nni = models["nnInteractive"];
    check(models.size() == 3 && nni.order == 1 && nni.dimensions == 3 && nni.supports_restore && nni.supports_lasso,
          "the models are read as before");
    check(nni.name == "nnInteractive" && nni.version == "v2.0" && nni.license == "CC BY-NC-SA 4.0" &&
            nni.url == "https://github.com/MIC-DKFZ/nnInteractive" &&
            nni.citation == "Isensee, F., Kr\xc3\xa4mer, L. (2025). nnInteractive.",
          "a model's card is read");
    check(models["SAM2"].name == "SAM 2" && models["SAM2"].version.empty() && models["SAM2"].url.empty(),
          "a card may be partial, and a field that is not text is left out");
    check(models["Old"].name.empty() && models["Old"].citation.empty(), "a model may have no card");
    bool failed = false;
    try { DeepLearningSegmentationModel::ParseRemotePipelines("not json"); }
    catch(IRISException &) { failed = true; }
    check(failed, "a reply that is not a list of models is an error");

    // A server that says it is connected and has these models. Nothing is
    // sent to it: the result of the status check is made here
    DeepLearningSegmentationModel *dls = gui->GetDeepLearningSegmentationModel();
    std::string value;
    check(!dls->GetModelCardIdModel()->GetValueAndDomain(value, nullptr) &&
            !dls->GetModelCardVersionModel()->GetValueAndDomain(value, nullptr),
          "without a server, there is no model to show a card for");
    SmartPtr<DeepLearningServerPropertiesModel> sp = DeepLearningServerPropertiesModel::New();
    sp->SetRemoteConnection(true);
    sp->SetHostname("localhost");
    sp->SetPort(1);
    dls->UpdateServerProperties(sp, true);
    DeepLearningSegmentationModel::StatusCheck result;
    result.hash = dls->GetStatusCheckRequest().hash;
    result.status = dls_model::NetworkStatus(dls_model::NETWORK_CONNECTED_COMPATIBLE);
    result.pipelines = models;
    dls->ApplyStatusCheckResponse(result);

    // The first model of the server is shown, and the models are listed in
    // the server's order under their names
    DeepLearningSegmentationModel::ModelCardDomain domain;
    bool valid = dls->GetModelCardIdModel()->GetValueAndDomain(value, &domain);
    std::string listed;
    for(auto it = domain.begin(); it != domain.end(); ++it)
      listed += it->first + "=" + it->second + ";";
    check(valid && value == "SAM2" && listed == "SAM2=SAM 2;nnInteractive=nnInteractive;Old=Old;",
          "the models are listed under their names, the first one chosen (" + value + "; " + listed + ")");
    check(!dls->GetModelCardVersionModel()->GetValueAndDomain(value, nullptr),
          "a field the server didn't send has nothing to show");

    dls->SetModelCardId("nnInteractive");
    check(dls->GetModelCardId() == "nnInteractive" && dls->GetModelCardVersion() == "v2.0" &&
            dls->GetModelCardLicense() == "CC BY-NC-SA 4.0" &&
            dls->GetModelCardURL() == "https://github.com/MIC-DKFZ/nnInteractive" &&
            dls->GetModelCardCitation() == nni.citation,
          "choosing a model shows its card");
    check(dls->GetModelCardPrompts() == "point,lasso,scribble",
          "with the kinds of prompts it takes, but for boxes (" + dls->GetModelCardPrompts() + ")");

    // The choice is kept when the server doesn't have the model
    result.pipelines.erase("nnInteractive");
    dls->ApplyStatusCheckResponse(result);
    check(dls->GetModelCardId() == "SAM2" && dls->GetModelCardPrompts() == "point",
          "without the chosen model, the first one is shown");
    result.pipelines = models;
    dls->ApplyStatusCheckResponse(result);
    check(dls->GetModelCardId() == "nnInteractive" && dls->GetModelCardVersion() == "v2.0",
          "and the chosen one again when it is back");

    // The tools with an AI mode offer the models of the server that they can
    // use, once deep learning segmentation is active
    auto *brush_models = gui->GetPaintbrushSettingsModel()->GetDeepLearningPipelineModel();
    auto *lasso_models = gui->GetPolygonSettingsModel()->GetDeepLearningPipelineModel();
    dls->SetIsActive(false);
    check(!brush_models->GetValueAndDomain(value, nullptr) && !lasso_models->GetValueAndDomain(value, nullptr),
          "the tools have no models while deep learning is not active");
    gui->ActivateDLS();
    check(dls->GetIsActive() && brush_models->GetValueAndDomain(value, nullptr) && value == "SAM2",
          "the brush uses the first model of the server (" + value + ")");
    check(lasso_models->GetValueAndDomain(value, nullptr) && value == "nnInteractive",
          "the lasso uses the first model that supports it (" + value + ")");

    // The mouse and the keys with a model that works with objects. A small
    // region with a label of its own is painted by hand to begin with
    {
    typedef SlicePointerEvent Ev;
    GenericSliceModel *sm = gui->GetSliceModel(0);
    SliceInteractionCoordinator *sic = gui->GetSliceInteractionCoordinator(0);
    DLSObjectInteractionModel *objects = gui->GetDLSObjectInteractionModel();
    SmartPtr<DummyViewportReporter> reporter = DummyViewportReporter::New();
    for(unsigned int i = 0; i < 3; i++)
      gui->GetSliceModel(i)->SetSizeReporter(reporter);
    gui->GetSliceCoordinator()->ResetViewToFitInAllWindows();
    sm->Update();
    Vector3i v = to_int(driver->GetCursorPosition());
    Vector2d w = sm->MapSliceToWindow(sm->MapImageToSlice(to_double(v) + Vector3d(0.5)));
    Vector2d x(w[0] / 2, 200 - w[1] / 2);
    auto send = [&](Ev::Type type, Ev::Button button = Ev::NO_BUTTON, int modifiers = Ev::NO_MODIFIER)
      { return sic->ProcessEvent(Ev(type, x, button, modifiers)); };
    auto hover = [&]() { return objects->GetHoverMask(0) != nullptr; };

    gs->SetToolbarMode(PAINTBRUSH_MODE);
    PaintbrushSettings pbs = gs->GetPaintbrushSettings();
    pbs.smart_mode = PAINTBRUSH_MANUAL;
    pbs.radius = 2;
    pbs.volumetric = false;
    gs->SetPaintbrushSettings(pbs);
    gs->SetDrawOverFilter(DrawOverFilter(PAINT_OVER_ALL, 0));
    gs->SetDrawingColorLabel(12);
    send(Ev::ENTER);
    send(Ev::PRESS, Ev::LEFT);
    send(Ev::RELEASE, Ev::LEFT);
    check(label_at(v) == 12, "a region is painted by hand");
    gs->SetDrawingColorLabel(13);

    pbs.smart_mode = PAINTBRUSH_DLS;
    gs->SetPaintbrushSettings(pbs);
    gui->GetPaintbrushSettingsModel()->GetDeepLearningPipelineModel()->SetValue("nnInteractive");
    check(gui->GetActiveDLSInteractionModel() == objects, "the brush works with objects");
    objects->Deselect();
    send(Ev::MOVE);
    check(!hover(), "a region with another label is not highlighted");
    sic->ProcessModifiers(Ev::CTRL);
    check(hover() && sic->GetMouseCursor() == MOUSE_CURSOR_POINTING_HAND,
          "until Ctrl is pressed, and the mouse cursor is a pointing hand");
    sic->ProcessModifiers(Ev::NO_MODIFIER);
    check(!hover() && sic->GetMouseCursor() == MOUSE_CURSOR_DEFAULT, "and not after it is let go");
    send(Ev::MOVE, Ev::NO_BUTTON, Ev::CTRL);
    bool before = hover();
    send(Ev::LEAVE);
    check(before && !hover(), "nothing is highlighted once the mouse leaves");

    send(Ev::ENTER);
    send(Ev::PRESS, Ev::LEFT, Ev::CTRL);
    send(Ev::RELEASE, Ev::LEFT, Ev::CTRL);
    check(objects->GetSelectedObject() && gs->GetDrawingColorLabel() == 12, "Ctrl+click selects the region and its label");
    check(sic->ProcessKeyEvent(SliceKeyEvent(SliceKeyEvent::KEY_ESCAPE)) && !objects->GetSelectedObject(),
          "and Esc deselects it");

    // Nobody listens at the server's port, so a click on a clear voxel fails,
    // and the view is asked to show a warning. The next click works as usual
    int n_warnings = 0;
    auto tag = sic->AddObserver(SliceInteractionModel::InteractionWarningEvent(),
                                [&](const itk::EventObject &) { n_warnings++; });
    Vector2d x_region = x;
    x = x + Vector2d(30, 0);
    size_t n_commits = seg->GetUndoManager()->GetNumberOfCommits();
    send(Ev::MOVE);
    Vector3i v_clear = gui->GetPaintbrushModel(0)->GetMousePosition();
    bool clear = label_at(v_clear) == 0;
    send(Ev::PRESS, Ev::LEFT);
    send(Ev::RELEASE, Ev::LEFT);
    check(clear && n_warnings == 1 && label_at(v_clear) == 0 && seg->GetUndoManager()->GetNumberOfCommits() == n_commits,
          "a click that fails on the server gives one warning (" + std::string(sic->GetLastWarning().what()) + ")");
    sic->RemoveObserver(tag);
    x = x_region;

    // The lasso only highlights while Ctrl is held and no polygon is drawn
    gs->SetToolbarMode(POLYGON_DRAWING_MODE);
    gui->GetPolygonSettingsModel()->SetDeepLearningMode(true);
    check(gui->GetActiveDLSInteractionModel() == objects, "the lasso works with objects");
    send(Ev::ENTER);
    send(Ev::MOVE);
    before = hover();
    sic->ProcessModifiers(Ev::CTRL);
    check(!before && hover(), "the lasso highlights the region when Ctrl is pressed");
    send(Ev::PRESS, Ev::LEFT, Ev::CTRL);
    send(Ev::RELEASE, Ev::LEFT, Ev::CTRL);
    check(objects->GetSelectedObject() != nullptr, "Ctrl+click selects it");
    sic->ProcessModifiers(Ev::NO_MODIFIER);
    send(Ev::PRESS, Ev::LEFT);
    send(Ev::RELEASE, Ev::LEFT);
    sic->ProcessModifiers(Ev::CTRL);
    check(!hover() && !sic->ProcessKeyEvent(SliceKeyEvent(SliceKeyEvent::KEY_ESCAPE)) && objects->GetSelectedObject(),
          "with a polygon started, nothing is highlighted, and Esc is left to the polygon");
    gui->GetPolygonDrawingModel(0)->Reset();
    check(sic->ProcessKeyEvent(SliceKeyEvent(SliceKeyEvent::KEY_ESCAPE)) && !objects->GetSelectedObject(),
          "without one, Esc deselects the region");
    gui->GetPolygonSettingsModel()->SetDeepLearningMode(false);
    gs->SetToolbarMode(CROSSHAIRS_MODE);
    }

    // They hear about it when the server's models change
    int n_brush_events = 0, n_lasso_events = 0;
    brush_models->AddObserver(DomainChangedEvent(), [&](const itk::EventObject &) { n_brush_events++; });
    lasso_models->AddObserver(DomainChangedEvent(), [&](const itk::EventObject &) { n_lasso_events++; });
    result.pipelines.erase("nnInteractive");
    dls->ApplyStatusCheckResponse(result);
    check(n_brush_events > 0 && n_lasso_events > 0 && !lasso_models->GetValueAndDomain(value, nullptr),
          "the tools are told when the models change");
    }
    }
  catch(std::exception &exc)
    {
    std::cerr << "Exception: " << exc.what() << std::endl;
    return EXIT_FAILURE;
    }

  std::cout << (n_failures ? "FAILED: " + std::to_string(n_failures) + " check(s)" : "PASSED") << std::endl;
  return n_failures ? EXIT_FAILURE : EXIT_SUCCESS;
}

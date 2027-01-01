// Test: the AI brush's objects with a real deep learning server (#217), through
// DeepLearningSegmentationModel. It needs a server, so it only runs when
// ITKSNAP_DLS_TEST_URL is set to host:port (e.g., localhost:8911), and is
// skipped otherwise. The server must be itksnap-dls 0.1.8 or newer.
//
//   1. The server is compatible and its 3D model can restore its state.
//   2. Clicks and a scribble make objects, through the real requests.
//   3. After an undo, the same click and the same scribble put the server
//      back (restore) and give exactly the same segmentation, also after
//      several scribbles, whose masks are all sent again.
//   4. With ITKSNAP_DLS_TEST_EVICT=1: when the server ends our session (here,
//      by starting three more sessions, which ends the oldest ones on servers
//      that keep three), the next click starts a new one and still works.
//      This also ends other clients' sessions on that server.

#include "GlobalUIModel.h"
#include "IRISApplication.h"
#include "GenericImageData.h"
#include "LabelImageWrapper.h"
#include "DeepLearningSegmentationModel.h"
#include "DLSObjectInteractionModel.h"
#include "DLSSimpleInteractionModel.h"
#include "GlobalState.h"
#include "UIReporterDelegates.h"
#include "UserRequestQueue.h"
#include "ImageIODelegates.h"
#include "IRISException.h"
#include "SystemInterface.h"
#include "ColorMap.h"
#include "itksys/SystemTools.hxx"
#include <itkImageRegionConstIteratorWithIndex.h>
#include <algorithm>
#include <chrono>
#include <cstdlib>
#include <iostream>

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

typedef DLSObjectInteractionModel Model;

// The image the interactions segment, with nnInteractive
static ImageWrapperBase *main_layer = nullptr;

static int n_failures = 0;

static void check(bool condition, const std::string &what)
{
  std::cout << (condition ? "  ok    " : "  FAIL  ") << what << std::endl;
  if(!condition)
    n_failures++;
}

static Model::Interaction Click(const Vector3i &p)
{
  Model::Interaction it;
  it.model_id = "nnInteractive";
  it.layer = main_layer;
  it.prompt.point = p;
  return it;
}

static Model::Interaction Stroke(const itk::ImageBase<3> *ref, const Vector3i &from, int length)
{
  Model::Interaction it;
  it.model_id = "nnInteractive";
  it.layer = main_layer;
  it.prompt.type = AbstractDLSBackend::Prompt::SCRIBBLE;
  it.prompt.point = from;
  it.prompt.mask = DLSMask(ref->GetLargestPossibleRegion());
  it.prompt.mask.AppendRun(to_itkIndex(from), length);
  return it;
}

// The labels, to compare segmentations
static std::vector<LabelType> Labels(LabelImageWrapper *seg)
{
  std::vector<LabelType> v;
  for(itk::ImageRegionConstIterator<LabelImageWrapper::ImageType> it(seg->GetImage(), seg->GetImage()->GetBufferedRegion());
      !it.IsAtEnd(); ++it)
    v.push_back(it.Get());
  return v;
}

static size_t Count(const std::vector<LabelType> &v)
{
  size_t n = 0;
  for(auto l : v)
    n += l ? 1 : 0;
  return n;
}

static size_t CountLabel(const std::vector<LabelType> &v, LabelType label)
{
  return std::count(v.begin(), v.end(), label);
}

// Whether all the voxels of a label are in one plane through a voxel, i.e.,
// they have its x, its y or its z
static bool InOnePlane(LabelImageWrapper *seg, LabelType label, const Vector3i &p)
{
  bool same[3] = { true, true, true };
  for(itk::ImageRegionConstIteratorWithIndex<LabelImageWrapper::ImageType> it(seg->GetImage(), seg->GetImage()->GetBufferedRegion());
      !it.IsAtEnd(); ++it)
    if(it.Get() == label)
      for(int d = 0; d < 3; d++)
        same[d] = same[d] && it.GetIndex()[d] == p[d];
  return same[0] || same[1] || same[2];
}

} // namespace

int DLSServerBackendTest(int argc, char *argv[])
{
  if(argc < 3)
    {
    std::cerr << "Usage: " << argv[0] << " DLSServerBackendTest <testdata_dir> <temp_dir>" << std::endl;
    return EXIT_FAILURE;
    }

  const char *server = getenv("ITKSNAP_DLS_TEST_URL");
  if(!server || !*server)
    {
    std::cout << "Skipped: set ITKSNAP_DLS_TEST_URL=host:port to run this test against a server" << std::endl;
    return 77;
    }
  std::string hostport = server;
  std::string host = hostport.substr(0, hostport.find(':'));
  int port = std::atoi(hostport.substr(hostport.find(':') + 1).c_str());

  std::string datadir = argv[1];
  std::string tmpdir = std::string(argv[2]) + "/DLSServerBackendTest";
  itksys::SystemTools::MakeDirectory(tmpdir);
  DummySystemInfoDelegate sidel(argv[0], tmpdir);
  SystemInterface::SetSystemInfoDelegate(&sidel);
  DummyColorMapPresetNameSource color_map_source;
  ColorMap::SetColorMapPresetNameSource(&color_map_source);

  try
    {
    SmartPtr<GlobalUIModel> gui = GlobalUIModel::New();
    IRISApplication *driver = gui->GetDriver();
    IRISWarningList wl;
    driver->OpenImage((datadir + "/MRIcrop-orig.gipl.gz").c_str(), MAIN_ROLE, wl);
    LabelImageWrapper *seg = driver->GetSelectedSegmentationLayer();
    driver->GetGlobalState()->SetDrawingColorLabel(1);

    std::cout << "Server " << host << ":" << port << std::endl;
    DeepLearningSegmentationModel *dls = gui->GetDeepLearningSegmentationModel();
    SmartPtr<DeepLearningServerPropertiesModel> sp = DeepLearningServerPropertiesModel::New();
    sp->SetRemoteConnection(true);
    sp->SetHostname(host);
    sp->SetPort(port);
    dls->UpdateServerProperties(sp, true);
    auto status = dls->AsyncCheckStatus(dls->GetStatusCheckRequest());
    dls->ApplyStatusCheckResponse(status);
    check(status.status.status == dls_model::NETWORK_CONNECTED_COMPATIBLE,
          "the server is compatible (" + status.status.message + ")");
    auto pipelines = dls->GetRemotePipelines();
    check(pipelines.count("nnInteractive") && pipelines["nnInteractive"].dimensions == 3 &&
            pipelines["nnInteractive"].supports_restore,
          "nnInteractive is a 3D model that can restore its state");

    SmartPtr<Model> model = Model::New();
    model->SetParentModel(gui);
    model->SetBackend(dls);

    // Always add to the selected object
    UserRequestQueue *queue = gui->GetUserRequestQueue();
    queue->AddObserver(UserRequestChangeEvent(), [queue](const itk::EventObject &) {
      queue->Answer<AddOrNewObjectRequest>(queue->GetCurrentId(), AddOrNewObjectRequest::Answer::ADD);
    });
    main_layer = driver->GetCurrentImageData()->GetMain();

    std::cout << "Interactions" << std::endl;
    Vector3i P(39, 55, 32), Q(45, 55, 32), S(30, 60, 32);
    check(model->Interact(Click(P)) == Model::APPLIED && Count(Labels(seg)) > 0,
          "a click makes an object (" + model->GetLastReason() + ")");
    auto after_click = Labels(seg);
    check(model->Interact(Click(Q)) == Model::APPLIED, "a second click (" + model->GetLastReason() + ")");
    auto after_two = Labels(seg);
    check(model->Interact(Stroke(seg->GetImage(), S, 8)) == Model::APPLIED,
          "a scribble (" + model->GetLastReason() + ")");
    auto after_scribble = Labels(seg);

    std::cout << "Undo, then the same again" << std::endl;
    driver->Undo();
    check(Labels(seg) == after_two, "undo goes back to after the second click");
    model->Interact(Stroke(seg->GetImage(), S, 8));
    check(Labels(seg) == after_scribble, "the same scribble gives exactly the same segmentation");
    driver->Undo();
    driver->Undo();
    check(Labels(seg) == after_click, "two undos go back to after the first click");
    model->Interact(Click(Q));
    check(Labels(seg) == after_two, "the same click gives exactly the same segmentation");

    // Several scribbles, then undo the last one and make it again. This time
    // the server is put back with the masks of all the earlier scribbles
    std::cout << "Several scribbles" << std::endl;
    model->Interact(Stroke(seg->GetImage(), S, 8));
    for(int i = 1; i <= 3; i++)
      model->Interact(Stroke(seg->GetImage(), S + Vector3i(0, 3 * i, 0), 8));
    auto after_four = Labels(seg);
    driver->Undo();
    auto t0 = std::chrono::steady_clock::now();
    model->Interact(Stroke(seg->GetImage(), S + Vector3i(0, 9, 0), 8));
    auto ms = std::chrono::duration_cast<std::chrono::milliseconds>(std::chrono::steady_clock::now() - t0).count();
    check(Labels(seg) == after_four, "the same scribble gives exactly the same segmentation (" +
                                       std::to_string(ms) + " ms, with putting the server back)");

    // The AI brush without objects, which models that can't restore their
    // state use, and 2D models, whose result is one slice
    std::cout << "Without objects" << std::endl;
    SmartPtr<DLSSimpleInteractionModel> simple = DLSSimpleInteractionModel::New();
    simple->SetParentModel(gui);
    simple->SetBackend(dls);
    DLSInteractionModel::Interaction click;
    click.layer = main_layer;
    click.view = 0;
    click.model_id = "nnInteractive";
    click.prompt.point = Vector3i(39, 55, 20);
    driver->GetGlobalState()->SetDrawingColorLabel(2);
    check(simple->Interact(click) == DLSInteractionModel::APPLIED && CountLabel(Labels(seg), 2) > 0,
          "a click with nnInteractive paints the result");
    click.model_id = "SAM2";
    click.prompt.point = Vector3i(39, 55, 45);
    driver->GetGlobalState()->SetDrawingColorLabel(3);
    driver->SetCursorPosition(click.prompt.point);
    check(simple->Interact(click) == DLSInteractionModel::APPLIED && CountLabel(Labels(seg), 3) > 0 &&
            InOnePlane(seg, 3, click.prompt.point),
          "a click with SAM2 paints the result in the slice of the click");

    if(getenv("ITKSNAP_DLS_TEST_EVICT"))
      {
      std::cout << "Lost sessions" << std::endl;
      for(int i = 0; i < 3; i++)
        {
        std::string cmd = "curl -s -o /dev/null -X POST -H 'Content-Type: application/json' "
                          "-d '{\"model\": \"nnInteractive\"}' http://" + hostport + "/v3/sessions";
        check(std::system(cmd.c_str()) == 0, "started another session on the server");
        }
      check(model->Interact(Click(Vector3i(35, 50, 30))) == Model::APPLIED,
            "a click after the server ended our session still works (" + model->GetLastReason() + ")");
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

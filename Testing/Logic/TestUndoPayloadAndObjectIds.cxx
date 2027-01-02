// Test: undo payloads and the AI brush's object ids in LabelImageWrapper
// (#217).
//
//   1. Painting and undo without the AI brush make no object ids and attach
//      no payloads, so they cost nothing.
//   2. A payload is called after its commit's label deltas are undone or
//      redone, so it sees the labels as they are after the undo or redo.
//   3. A commit with only a payload (no voxels changed) is kept.
//   4. Object ids are made on demand, all 0, and an object id delta goes
//      forward and back exactly.
//   5. Loading a segmentation drops the object ids.
//
// Usage: TestUndoPayloadAndObjectIds <testdata_dir> <temp_dir>

#include "IRISApplication.h"
#include "GenericImageData.h"
#include "LabelImageWrapper.h"
#include "UndoDataManager.h"
#include "ImageIODelegates.h"
#include "UIReporterDelegates.h"
#include "IRISException.h"
#include <itksys/SystemTools.hxx>
#include <iostream>
#include <string>
#include <vector>

namespace
{

class SimpleSystemInfoDelegate : public SystemInfoDelegate
{
public:
  SimpleSystemInfoDelegate(const char *argv0, std::string tmp)
    : m_Exe(argv0), m_Temp(tmp) {}

  std::string GetApplicationDirectory() override
    { return itksys::SystemTools::GetFilenamePath(m_Exe); }
  std::string GetApplicationFile() override { return m_Exe; }
  std::string GetApplicationPermanentDataLocation() override { return ".itksnap_test"; }
  std::string GetUserDocumentsLocation() override { return ".itksnap_test"; }
  std::string GetTempDirectory() override { return m_Temp; }
  std::string EncodeServerURL(const std::string &url) override { return url; }
  void LoadResourceAsImage2D(std::string, GrayscaleImage *) override {}
  void LoadResourceAsRegistry(std::string, Registry &) override {}
  void WriteRGBAImage2D(std::string, RGBAImageType *) override {}

private:
  std::string m_Exe, m_Temp;
};

class SimpleColorMapSource : public AbstractColorMapPresetNameSource
{
public:
  std::string GetPresetName(ColorMap::SystemPreset p, bool) override
    { return "Preset " + std::to_string(static_cast<int>(p)); }
};

static int n_failures = 0;

static void Check(bool condition, const std::string &what)
{
  std::cout << (condition ? "  ok    " : "  FAIL  ") << what << std::endl;
  if(!condition)
    n_failures++;
}

typedef LabelImageWrapper::ImageType LabelImage;
typedef itk::ImageRegion<3> RegionType;

// Set every voxel of a region to a value, returning the delta (new minus old)
// the way the undo system stores it
template <class TImage>
UndoDelta<typename TImage::PixelType> *SetRegion(TImage *image, const RegionType &region,
                                                  typename TImage::PixelType value)
{
  auto *delta = new UndoDelta<typename TImage::PixelType>();
  delta->SetRegion(region);
  itk::ImageRegionIterator<TImage> it(image, region);
  for(; !it.IsAtEnd(); ++it)
    {
    delta->Encode(value - it.Get());
    it.Set(value);
    }
  delta->FinishEncoding();
  return delta;
}

// A payload that records when it is called, and the label of a voxel then
class RecordingPayload : public UndoCommitPayload
{
public:
  irisITKObjectMacro(RecordingPayload, UndoCommitPayload)

  static Pointer Make(LabelImageWrapper *seg, itk::Index<3> voxel, std::vector<std::string> *log)
  {
    Pointer p = New();
    p->m_Seg = seg;
    p->m_Voxel = voxel;
    p->m_Log = log;
    return p;
  }

  void OnUndo() override
    { m_Log->push_back("undo:" + std::to_string(m_Seg->GetImage()->GetPixel(m_Voxel))); }
  void OnRedo() override
    { m_Log->push_back("redo:" + std::to_string(m_Seg->GetImage()->GetPixel(m_Voxel))); }

protected:
  RecordingPayload() {}
  virtual ~RecordingPayload() {}

  LabelImageWrapper *m_Seg = nullptr;
  itk::Index<3> m_Voxel;
  std::vector<std::string> *m_Log = nullptr;
};

static bool LastCommitHasPayload(LabelImageWrapper *seg)
{
  auto *um = seg->GetUndoManager();
  return um->GetNumberOfCommits() > 0 && um->PeekCommit(um->GetNumberOfCommits() - 1).GetPayload();
}

} // namespace

int TestUndoPayloadAndObjectIds(int argc, char *argv[])
{
  if(argc < 3)
    {
    std::cerr << "Usage: " << argv[0] << " TestUndoPayloadAndObjectIds <testdata_dir> <temp_dir>" << std::endl;
    return 1;
    }

  std::string data_dir = argv[1], temp_dir = argv[2];
  itksys::SystemTools::MakeDirectory(temp_dir);

  SimpleSystemInfoDelegate sidel(argv[0], temp_dir);
  SystemInterface::SetSystemInfoDelegate(&sidel);
  SimpleColorMapSource cmSource;
  ColorMap::SetColorMapPresetNameSource(&cmSource);

  try
    {
    auto app = IRISApplication::New();
    IRISWarningList wl;
    app->OpenImage((data_dir + "/MRIcrop-orig.gipl.gz").c_str(), MAIN_ROLE, wl);
    app->OpenImage((data_dir + "/MRIcrop-seg.gipl.gz").c_str(), LABEL_ROLE, wl);
    LabelImageWrapper *seg = app->GetSelectedSegmentationLayer();
    auto *labels = seg->GetModifiableImage();

    // A small block of voxels to paint, and a voxel in it
    RegionType block({{ 10, 10, 10 }}, {{ 4, 3, 2 }});
    itk::Index<3> voxel = {{ 11, 11, 10 }};
    LabelType before = labels->GetPixel(voxel);

    // ── 1. No AI brush, no cost ────────────────────────────────────────────
    std::cout << "Without the AI brush:" << std::endl;
    Check(!seg->HasObjectIds() && !seg->GetObjectIdImage(), "a loaded segmentation has no object ids");
    seg->StoreUndoPoint("Paint", SetRegion(labels, block, (LabelType) 7));
    Check(!LastCommitHasPayload(seg), "painting attaches no payload");
    seg->Undo();
    Check(labels->GetPixel(voxel) == before, "undo puts the voxel back");
    seg->Redo();
    Check(labels->GetPixel(voxel) == 7, "redo paints it again");
    Check(!seg->HasObjectIds(), "and none of this made object ids");

    // ── 2. A payload sees the labels after the undo or redo ────────────────
    std::cout << "Payloads:" << std::endl;
    std::vector<std::string> log;
    seg->StoreUndoPoint("Paint with a payload", SetRegion(labels, block, (LabelType) 9),
                        RecordingPayload::Make(seg, voxel, &log));
    Check(LastCommitHasPayload(seg), "the commit has the payload");
    seg->Undo();
    seg->Redo();
    Check(log == std::vector<std::string>({ "undo:7", "redo:9" }),
          "the payload is called after the labels are undone (7) and redone (9)");

    // ── 3. A commit with only a payload ────────────────────────────────────
    log.clear();
    size_t n_commits = seg->GetUndoManager()->GetNumberOfCommits();
    bool stored = seg->StoreUndoPoint("Payload only", nullptr, RecordingPayload::Make(seg, voxel, &log));
    Check(stored && seg->GetUndoManager()->GetNumberOfCommits() == n_commits + 1,
          "a commit with a payload and no voxel changes is kept");
    seg->Undo();
    Check(log == std::vector<std::string>({ "undo:9" }) && labels->GetPixel(voxel) == 9,
          "undoing it calls the payload and changes no voxels");
    seg->Redo();
    Check(!seg->StoreUndoPoint("Nothing", nullptr), "a commit with neither is still dropped");

    // ── 4. Object ids ──────────────────────────────────────────────────────
    std::cout << "Object ids:" << std::endl;
    auto *ids = seg->GetOrCreateObjectIdImage();
    Check(ids && seg->HasObjectIds() && seg->GetObjectIdImage() == ids, "object ids are made on demand");
    Check(ids->GetBufferedRegion() == labels->GetBufferedRegion(), "with the label image's region");
    bool all_zero = true;
    for(itk::ImageRegionConstIterator<LabelImageWrapper::ObjectIdImageType> it(ids, ids->GetBufferedRegion());
        !it.IsAtEnd(); ++it)
      all_zero &= (it.Get() == 0);
    Check(all_zero, "all 0");

    LabelImageWrapper::ObjectIdDelta *id_delta = SetRegion(ids, block, (LabelImageWrapper::ObjectIdType) 1000);
    seg->ApplyObjectIdDelta(seg->GetTimePointIndex(), id_delta, false);
    Check(ids->GetPixel(voxel) == 0, "an object id delta applied backward undoes the change");
    seg->ApplyObjectIdDelta(seg->GetTimePointIndex(), id_delta, true);
    Check(ids->GetPixel(voxel) == 1000, "and forward redoes it");
    delete id_delta;

    // ── 5. Loading a segmentation drops them ───────────────────────────────
    std::cout << "Loading:" << std::endl;
    app->OpenImage((data_dir + "/MRIcrop-seg.gipl.gz").c_str(), LABEL_ROLE, wl);
    seg = app->GetSelectedSegmentationLayer();
    Check(!seg->HasObjectIds() && !seg->GetObjectIdImage(), "a newly loaded segmentation has no object ids");
    }
  catch(std::exception &exc)
    {
    std::cerr << "Exception: " << exc.what() << std::endl;
    return 1;
    }

  std::cout << (n_failures ? "FAILED: " + std::to_string(n_failures) + " check(s)" : "PASSED") << std::endl;
  return n_failures ? 1 : 0;
}

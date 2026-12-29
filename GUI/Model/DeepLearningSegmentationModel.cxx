#include "DeepLearningSegmentationModel.h"
#include "json/json.h"
#include "GenericImageData.h"
#include "GlobalUIModel.h"
#include "PropertyModel.h"
#include "RESTClient.h"
#include "IRISApplication.h"
#include "IRISException.h"
#include "UIReporterDelegates.h"
#include "LabelImageWrapper.h"
#include "AllPurposeProgressAccumulator.h"
#include "base64.h"
#include <chrono>
#include <regex>
#include <functional>
#include <cstring>
#include <list>
#include "itksys/MD5.h"

// Minimum server version. Servers before 0.1.6 give every session the same ID,
// so two clients of one server overwrite each other's sessions, and servers
// before 0.1.7 can't restore a session's state, which the AI brush's objects
// need for undo and redo, and don't have the v3 API, which sends masks as runs.
// 0.1.7 would still work, but 0.1.8 has the nnInteractive v2.0 model and the
// models' information cards, and most users have to update the server for
// this version of ITK-SNAP anyway, so we ask for the latest
const char *DeepLearningSegmentationModel::MINIMUM_SERVER_VERSION = "0.1.8";

typedef std::chrono::high_resolution_clock Clock;

#if defined(ITKZLIB) && !defined(ITK_USE_SYSTEM_ZLIB)
#include "itk_zlib.h"
#else
#include "zlib.h"
#endif

bool gzipInflate( const std::string& compressedBytes, std::string& uncompressedBytes )
{
  if ( compressedBytes.size() == 0 )
  {
    uncompressedBytes = compressedBytes ;
    return true ;
  }

  uncompressedBytes.clear();
  constexpr unsigned buffer_size = 1024 * 1024;
  std::vector<unsigned char> buffer(buffer_size);

  z_stream strm;
  strm.next_in = (Bytef *) compressedBytes.c_str();
  strm.avail_in = compressedBytes.size() ;
  strm.total_out = 0;
  strm.zalloc = Z_NULL;
  strm.zfree = Z_NULL;

  bool done = false ;

  if (inflateInit2(&strm, (16+MAX_WBITS)) != Z_OK)
  {
    return false;
  }

  while (!done)
  {
    strm.next_out = buffer.data();
    strm.avail_out = buffer_size;

           // strm.next_out = (Bytef *) (uncomp + strm.total_out);
           // strm.avail_out = uncompLength - strm.total_out;

           // Inflate another chunk.
    size_t n0 = strm.total_out;
    int err = inflate (&strm, Z_SYNC_FLUSH);
    size_t n = strm.total_out - n0;

           // Paste the read bytes
    uncompressedBytes.append((char *) buffer.data(), n);

    if (err == Z_STREAM_END) done = true;
    else if (err != Z_OK)  {
      break;
    }
  }

  if (inflateEnd (&strm) != Z_OK) {
    return false;
  }

  return true ;
}

bool gzipDeflate(const char *uncompressedBytes, size_t n_bytes, std::string& compressedBytes)
{
  compressedBytes.clear();
  if (n_bytes == 0)
  {
    return true;
  }

  constexpr unsigned buffer_size = 1024 * 1024;
  std::vector<unsigned char> buffer(buffer_size);

  z_stream strm;
  strm.next_in = (Bytef *) uncompressedBytes;
  strm.avail_in = n_bytes;
  strm.total_out = 0;
  strm.zalloc = Z_NULL;
  strm.zfree = Z_NULL;

  bool done = false ;

  if (deflateInit2(&strm, Z_DEFAULT_COMPRESSION, Z_DEFLATED, 15 | 16, 8, Z_DEFAULT_STRATEGY) != Z_OK)
  {
    return false;
  }

  while (!done)
  {
    strm.next_out = buffer.data();
    strm.avail_out = buffer_size;
    size_t n0 = strm.total_out;
    int err = deflate(&strm, Z_FINISH);
    size_t n = strm.total_out - n0;

    // Paste the read bytes
    compressedBytes.append((char *) buffer.data(), n);

    if (err == Z_STREAM_END) done = true;
    else if (err != Z_OK)  {
      break;
    }
  }

  if (deflateEnd(&strm) != Z_OK) {
    return false;
  }

  return true ;
}

template <class T>
std::string get_numpy_type()
{
  auto &type = typeid(T);
  if (type == typeid(int8_t))    return "int8";
  if (type == typeid(uint8_t))   return "uint8";
  if (type == typeid(int16_t))   return "int16";
  if (type == typeid(uint16_t))  return "uint16";
  if (type == typeid(int32_t))   return "int32";
  if (type == typeid(uint32_t))  return "uint32";
  if (type == typeid(int64_t))   return "int64";
  if (type == typeid(uint64_t))  return "uint64";
  if (type == typeid(float))     return "float32";
  if (type == typeid(double))    return "float64";
  return "unknown";
}

// The metadata the server needs to read an image we send: its size and
// geometry, and the type of its voxels
template <unsigned int VDim>
void AddImageMetadata(RESTMultipartData &mpd, const itk::ImageBase<VDim> *image,
                      unsigned int components, const std::string &component_type)
{
  Json::Value root(Json::objectValue);
  root["dimensions"] = Json::Value(Json::arrayValue);
  root["spacing"] = Json::Value(Json::arrayValue);
  root["origin"] = Json::Value(Json::arrayValue);
  root["direction"] = Json::Value(Json::arrayValue);
  root["components_per_pixel"] = Json::Value(components);
  root["component_type"] = component_type;
  for(unsigned int i = 0; i < VDim; i++)
  {
    root["dimensions"].append((int) image->GetBufferedRegion().GetSize()[i]);
    root["origin"].append((double) image->GetOrigin()[i]);
    root["spacing"].append((double) image->GetSpacing()[i]);
    for(unsigned int j = 0; j < VDim; j++)
      root["direction"].append((double)image->GetDirection()(i,j));
  }
  std::ostringstream oss;
  oss << root;
  mpd.addString("metadata", "application/json", oss.str());
}

template <class TImage>
void EncodeImage(RESTMultipartData &mpd, TImage *image, std::string &buffer_storage, double reserve_ratio = 1.0,
                 const char *field = "file", bool add_metadata = true)
{
  // Encode the raw data
  image->Update();
  size_t n_bytes_raw = image->GetPixelContainer()->Size() * sizeof(typename TImage::InternalPixelType);
  buffer_storage.reserve((size_t) (n_bytes_raw * reserve_ratio));
  gzipDeflate((char*)image->GetBufferPointer(), n_bytes_raw, buffer_storage);
  mpd.addBytes(field, "application/gzip", "image.gz", buffer_storage.c_str(), buffer_storage.size());
  if(add_metadata)
    AddImageMetadata<TImage::ImageDimension>(mpd, image, image->GetNumberOfComponentsPerPixel(),
                                             get_numpy_type<typename TImage::InternalPixelType>());
}


// Masks travel to and from the server as the runs of their voxels within their
// bounding box (the v3 API), which is much less data than the whole volume. The
// data is a gzipped array of little-endian 32-bit numbers: the box (x0, y0, z0,
// sx, sy, sz, the index of its first voxel in the image and its size), and then
// for each row of the box, x fastest, the lengths of the runs along the row.
// The runs alternate off and on, starting with an off run, which may be 0, and
// they add up to sx. An empty mask is a box of size 0 with no runs. A 2D mask
// is a box one voxel deep. The server does the same in itksnap_dls/masks.py
static void
AppendWord(std::string &out, uint32_t v)
{
  for (int i = 0; i < 4; i++)
    out.push_back((char) ((v >> (8 * i)) & 0xff));
}

static uint32_t
ReadWord(const std::string &in, size_t i)
{
  const unsigned char *p = (const unsigned char *) in.data() + 4 * i;
  return p[0] | (p[1] << 8) | (p[2] << 16) | ((uint32_t) p[3] << 24);
}

// Encode a mask on the grid of an image region (the segmentation)
static std::string
EncodeMaskRuns(const DLSMask &mask, const itk::ImageRegion<3> &image_region)
{
  if (!mask.IsEmpty() && mask.GetImageRegion() != image_region)
    throw IRISException("A mask sent to the deep learning server does not match the segmentation");

  std::string raw;
  const auto &box = mask.GetBoundingBox();
  if (mask.IsEmpty())
  {
    for (int i = 0; i < 6; i++)
      AppendWord(raw, 0);
  }
  else
  {
    for (unsigned int d = 0; d < 3; d++)
      AppendWord(raw, box.GetIndex(d) - image_region.GetIndex(d));
    for (unsigned int d = 0; d < 3; d++)
      AppendWord(raw, box.GetSize(d));

    // The runs of each row alternate off and on along the box, starting with
    // an off run, so they are the gaps between the row's pieces and the pieces
    itk::IndexValueType x_end = box.GetIndex(0) + (itk::IndexValueType) box.GetSize(0);
    for (itk::IndexValueType z = box.GetIndex(2); z <= box.GetUpperIndex()[2]; z++)
      for (itk::IndexValueType y = box.GetIndex(1); y <= box.GetUpperIndex()[1]; y++)
      {
        itk::IndexValueType x = box.GetIndex(0);
        for (const auto &p : mask.GetRowPieces(y, z))
        {
          AppendWord(raw, p.x0 - x);
          AppendWord(raw, p.x1 - p.x0);
          x = p.x1;
        }
        if (x < x_end)
          AppendWord(raw, x_end - x);
      }
  }

  std::string gz;
  if (!gzipDeflate(raw.data(), raw.size(), gz))
    throw IRISException("Error compressing a mask for the deep learning server");
  return gz;
}

// Add an encoded mask to a form, as a field with a given name
static void
AddMask(RESTMultipartData &mpd, const char *field, const DLSMask &mask, const itk::ImageRegion<3> &image_region,
        std::string &storage)
{
  storage = EncodeMaskRuns(mask, image_region);
  mpd.addBytes(field, "application/gzip", "mask.gz", storage.data(), storage.size());
}

// The mask in a reply from the server (base64 in "mask"), on an image region:
// the segmentation, or for a 2D model, the slice as a region one voxel deep.
// Throws if it is not a valid mask for the region
static DLSMask
DecodeMaskRuns(const Json::Value &reply, const itk::ImageRegion<3> &region)
{
  if (!reply.isObject() || !reply["mask"].isString())
    throw IRISException("The deep learning server returned an unexpected reply");
  std::string raw;
  if (!gzipInflate(base64::from_base64(reply["mask"].asString()), raw) || raw.size() % 4 || raw.size() < 24)
    throw IRISException("The deep learning server returned a mask that could not be read");

  size_t n = raw.size() / 4, i = 6;
  uint64_t x0 = ReadWord(raw, 0), y0 = ReadWord(raw, 1), z0 = ReadWord(raw, 2);
  uint64_t sx = ReadWord(raw, 3), sy = ReadWord(raw, 4), sz = ReadWord(raw, 5);
  DLSMask mask(region);
  if (sx == 0 || sy == 0 || sz == 0)
  {
    if (sx || sy || sz || n != 6)
      throw IRISException("The deep learning server returned a mask that could not be read");
    return mask;
  }
  if (x0 + sx > region.GetSize(0) || y0 + sy > region.GetSize(1) || z0 + sz > region.GetSize(2))
    throw IRISException("The deep learning server returned a mask that does not match the image");

  for (uint64_t z = 0; z < sz; z++)
    for (uint64_t y = 0; y < sy; y++)
    {
      bool on = false;
      for (uint64_t x = 0; x < sx; on = !on)
      {
        if (i >= n)
          throw IRISException("The deep learning server returned a mask that could not be read");
        uint64_t length = ReadWord(raw, i++);
        if (x + length > sx)
          throw IRISException("The deep learning server returned a mask that could not be read");
        if (on && length)
          mask.AppendRun({ { region.GetIndex(0) + (itk::IndexValueType) (x0 + x),
                             region.GetIndex(1) + (itk::IndexValueType) (y0 + y),
                             region.GetIndex(2) + (itk::IndexValueType) (z0 + z) } },
                         length);
        x += length;
      }
    }
  if (i != n)
    throw IRISException("The deep learning server returned a mask that could not be read");
  return mask;
}

// The mask in a reply from a 2D model, as voxels of the segmentation. The
// model works on the slice shown in a slice view (the one the cursor is in),
// so its mask is in the pixels of that slice, and the image region of the
// mask we return is the slice as a region of the segmentation
static DLSMask
DecodeSliceMask(const Json::Value &reply, LabelImageWrapper *seg, unsigned int view, const Vector3d &cursor)
{
  // The mask in the slice, which the server sends one voxel deep
  auto *slice = seg->GetSlice(DisplaySliceIndex(view, DISPLAY_SLICE_MAIN));
  slice->Update();
  auto sr = slice->GetBufferedRegion();
  itk::ImageRegion<3> slice_region({ { sr.GetIndex(0), sr.GetIndex(1), 0 } }, { { sr.GetSize(0), sr.GetSize(1), 1 } });
  DLSMask slice_mask = DecodeMaskRuns(reply, slice_region);

  // The voxel of a pixel of the slice
  const ImageCoordinateTransform *xfm = seg->GetImageGeometry()->GetDisplayToImageTransform(view);
  double z = seg->MapImageCIndexToSliceCIndex(view, cursor + Vector3d(0.5))[2];
  auto voxel = [&](itk::IndexValueType u, itk::IndexValueType v) {
    Vector3d x = xfm->TransformPoint(Vector3d(u + 0.5, v + 0.5, z));
    return itk::Index<3>({ { (itk::IndexValueType) std::floor(x[0]), (itk::IndexValueType) std::floor(x[1]),
                             (itk::IndexValueType) std::floor(x[2]) } });
  };

  // The slice as a region of the segmentation, from its corners
  itk::Index<3> c0 = voxel(sr.GetIndex(0), sr.GetIndex(1)), c1 = voxel(sr.GetUpperIndex()[0], sr.GetUpperIndex()[1]);
  itk::ImageRegion<3> region;
  for (unsigned int d = 0; d < 3; d++)
  {
    region.SetIndex(d, std::min(c0[d], c1[d]));
    region.SetSize(d, std::abs(c1[d] - c0[d]) + 1);
  }
  if (!region.Crop(seg->GetBufferedRegion()))
    throw IRISException("The slice segmented by the deep learning server is outside of the segmentation");

  std::vector<itk::Index<3>> voxels;
  voxels.reserve(slice_mask.GetCount());
  slice_mask.ForEachRun([&](const itk::Index<3> &start, size_t length) {
    for (size_t i = 0; i < length; i++)
    {
      itk::Index<3> idx = voxel(start[0] + i, start[1]);
      if (region.IsInside(idx))
        voxels.push_back(idx);
    }
  });
  return DLSMask::FromVoxels(region, std::move(voxels));
}

// What the server calls each type of prompt
static const char *
PromptKind(AbstractDLSBackend::Prompt::Type type)
{
  return type == AbstractDLSBackend::Prompt::POINT ? "point"
         : type == AbstractDLSBackend::Prompt::LASSO ? "lasso" : "scribble";
}

// Send a click: the voxel (x, y, z for a 3D model, x, y for a 2D one), and
// whether it adds to the object or takes away from it
template <class TClient>
static bool
PostPoint(TClient &cli, const std::string &session, const std::vector<int> &point, bool foreground)
{
  Json::Value body(Json::objectValue);
  body["point"] = Json::Value(Json::arrayValue);
  for (int v : point)
    body["point"].append(v);
  body["foreground"] = foreground;
  cli.SetRequestHeader("Content-Type", "application/json");
  bool rc = cli.Post("v3/sessions/%s/point", "%s", session.c_str(), Json::FastWriter().write(body).c_str());
  cli.ClearRequestHeaders();
  return rc;
}

// Send a scribble or a lasso (kind is "scribble" or "lasso") as a mask. The
// encoded mask is kept in storage until the request is sent
template <class TClient>
static bool
PostMaskInteraction(TClient &cli, const std::string &session, const char *kind, const DLSMask &mask,
                    const itk::ImageRegion<3> &image_region, bool foreground, std::string &storage)
{
  RESTMultipartData mpd;
  AddMask(mpd, "mask", mask, image_region, storage);
  mpd.addString("foreground", "text/plain", foreground ? "true" : "false");
  return cli.PostMultipart("v3/sessions/%s/%s", &mpd, session.c_str(), kind);
}

DeepLearningSegmentationModel::DeepLearningSegmentationModel()
{
  m_ServerModel =
    wrapGetterSetterPairAsProperty(this, &Self::GetServerValueAndRange, &Self::SetServerValue);

  m_IsActiveModel = NewSimpleConcreteProperty(false);
  this->Rebroadcast(m_IsActiveModel, ValueChangedEvent(), ServerChangeEvent());

  m_IsServerConfiguredModel = wrapGetterSetterPairAsProperty(this, &Self::GetServerIsConfiguredValue);
  m_IsServerConfiguredModel->RebroadcastFromSourceProperty(m_ServerModel);

  m_ServerDisplayURLModel = wrapGetterSetterPairAsProperty(this, &Self::GetServerDisplayURLValue);
  m_ServerDisplayURLModel->RebroadcastFromSourceProperty(m_ServerModel);

  m_ProxyURLModel = NewSimpleConcreteProperty(std::string());

  // Substatuses
  m_NetworkStatusModel =
    NewSimpleConcreteProperty(dls_model::NetworkStatus(dls_model::NETWORK_NOT_CONNECTED));
  m_TunnelStatusModel =
    NewSimpleConcreteProperty(dls_model::TunnelStatus(dls_model::TUNNEL_ESTABLISHING));
  m_LocalServerStatusModel =
    NewSimpleConcreteProperty(dls_model::LocalServerStatus(dls_model::LOCAL_SERVER_STARTING));

  // Server status model
  m_ServerStatusModel =
    wrapGetterSetterPairAsProperty(this, &Self::GetServerStatusValue);
  m_ServerStatusModel->RebroadcastFromSourceProperty(m_NetworkStatusModel);
  m_ServerStatusModel->RebroadcastFromSourceProperty(m_TunnelStatusModel);
  m_ServerStatusModel->RebroadcastFromSourceProperty(m_LocalServerStatusModel);
  m_ServerStatusModel->Rebroadcast(m_ServerModel, ValueChangedEvent(), ValueChangedEvent());
  m_ServerStatusModel->Rebroadcast(m_ServerModel, DomainChangedEvent(), ValueChangedEvent());

  m_ServerProgressModel = NewRangedConcreteProperty(0., 0., 0., 0.);

  // The model whose information card is shown, and the fields of the card.
  // The list of models changes with the status of the server, and the fields
  // also change with the model that is chosen
  m_ModelCardIdModel = wrapGetterSetterPairAsProperty(
    this, &Self::GetModelCardIdValueAndRange, &Self::SetModelCardIdValue);
  m_ModelCardIdModel->Rebroadcast(m_ServerStatusModel, ValueChangedEvent(), ValueChangedEvent());
  m_ModelCardIdModel->Rebroadcast(m_ServerStatusModel, ValueChangedEvent(), DomainChangedEvent());

  m_ModelCardVersionModel = wrapGetterSetterPairAsProperty(this, &Self::GetModelCardVersionValue);
  m_ModelCardURLModel = wrapGetterSetterPairAsProperty(this, &Self::GetModelCardURLValue);
  m_ModelCardPromptsModel = wrapGetterSetterPairAsProperty(this, &Self::GetModelCardPromptsValue);
  m_ModelCardCitationModel = wrapGetterSetterPairAsProperty(this, &Self::GetModelCardCitationValue);
  m_ModelCardLicenseModel = wrapGetterSetterPairAsProperty(this, &Self::GetModelCardLicenseValue);
  for(AbstractSimpleStringProperty *field : { m_ModelCardVersionModel.GetPointer(),
                                              m_ModelCardURLModel.GetPointer(),
                                              m_ModelCardPromptsModel.GetPointer(),
                                              m_ModelCardCitationModel.GetPointer(),
                                              m_ModelCardLicenseModel.GetPointer() })
  {
    field->Rebroadcast(m_ServerStatusModel, ValueChangedEvent(), ValueChangedEvent());
    field->Rebroadcast(m_ModelCardIdModel, ValueChangedEvent(), ValueChangedEvent());
  }

  // Set up the progress command
  m_ProgressCommand = itk::MemberCommand<Self>::New();
  m_ProgressCommand->SetCallbackFunction(this, &Self::ProgressCallback);

  this->Rebroadcast(m_ServerModel, ValueChangedEvent(), ServerChangeEvent());
  this->Rebroadcast(m_ServerModel, DomainChangedEvent(), ServerChangeEvent());

  // Initialize the cookie jar
  m_RESTSharedData = new RESTSharedDataType();
}

DeepLearningSegmentationModel::~DeepLearningSegmentationModel()
{
  delete m_RESTSharedData;
}

dls_model::ConnectionStatus
DeepLearningSegmentationModel::MergeStatuses()
{
  auto *sp = GetServerProperties();
  auto status_net = this->GetNetworkStatus();
  auto status_tun = this->GetTunnelStatus();
  auto status_loc = this->GetLocalServerStatus();

  if(sp && sp->GetRemoteConnection())
  {
    if(sp->GetUseSSHTunnel())
    {
      switch(status_net.status)
      {
        case dls_model::NETWORK_NOT_CONNECTED:
        case dls_model::NETWORK_CHECKING:
          switch(status_tun.status)
          {
            case dls_model::TUNNEL_ESTABLISHING:
              return dls_model::ConnectionStatus(dls_model::CONN_TUNNEL_ESTABLISHING);
            case dls_model::TUNNEL_FAILED:
              return dls_model::ConnectionStatus(dls_model::CONN_TUNNEL_FAILED, status_tun.message);
            case dls_model::TUNNEL_CREATED:
              if(status_net.status == dls_model::NETWORK_CHECKING)
                return dls_model::ConnectionStatus(dls_model::CONN_CHECKING);
              else
                return dls_model::ConnectionStatus(dls_model::CONN_NOT_CONNECTED, status_net.message);
          }
        case dls_model::NETWORK_CONNECTED_COMPATIBLE:
          return dls_model::ConnectionStatus(dls_model::CONN_CONNECTED, status_net.message);
        case dls_model::NETWORK_CONNECTED_INCOMPATIBLE:
          return dls_model::ConnectionStatus(dls_model::CONN_INCOMPATIBLE, status_net.message);
      }
    }
    else
    {
      switch(status_net.status)
      {
        case dls_model::NETWORK_NOT_CONNECTED:
          return dls_model::ConnectionStatus(dls_model::CONN_NOT_CONNECTED, status_net.message);
        case dls_model::NETWORK_CHECKING:
          return  dls_model::ConnectionStatus(dls_model::CONN_CHECKING);
        case dls_model::NETWORK_CONNECTED_COMPATIBLE:
          return  dls_model::ConnectionStatus(dls_model::CONN_CONNECTED, status_net.message);
        case dls_model::NETWORK_CONNECTED_INCOMPATIBLE:
          return  dls_model::ConnectionStatus(dls_model::CONN_INCOMPATIBLE, status_net.message);
      }
    }
  }
  else if(sp)
  {
    switch(status_loc.status)
    {
      case dls_model::LOCAL_SERVER_FAILED:
        return dls_model::ConnectionStatus(dls_model::CONN_LOCAL_SERVER_FAILED, status_net.message);
      case dls_model::LOCAL_SERVER_STARTING:
        switch(status_net.status)
        {
          case dls_model::NETWORK_NOT_CONNECTED:
          case dls_model::NETWORK_CHECKING:
            return dls_model::ConnectionStatus(dls_model::CONN_LOCAL_SERVER_STARTING);
          case dls_model::NETWORK_CONNECTED_COMPATIBLE:
            return dls_model::ConnectionStatus(dls_model::CONN_CONNECTED, status_net.message);
          case dls_model::NETWORK_CONNECTED_INCOMPATIBLE:
            return dls_model::ConnectionStatus(dls_model::CONN_INCOMPATIBLE, status_net.message);
        }
      case dls_model::LOCAL_SERVER_ESTABLISHED:
        switch(status_net.status)
        {
          case dls_model::NETWORK_NOT_CONNECTED:
            return dls_model::ConnectionStatus(dls_model::CONN_NOT_CONNECTED, status_net.message);
          case dls_model::NETWORK_CHECKING:
            return dls_model::ConnectionStatus(dls_model::CONN_LOCAL_SERVER_STARTING);
          case dls_model::NETWORK_CONNECTED_COMPATIBLE:
            return dls_model::ConnectionStatus(dls_model::CONN_CONNECTED, status_net.message);
          case dls_model::NETWORK_CONNECTED_INCOMPATIBLE:
            return dls_model::ConnectionStatus(dls_model::CONN_INCOMPATIBLE, status_net.message);
        }
    }
  }
  else
  {
    return dls_model::ConnectionStatus(dls_model::CONN_NO_SERVER);
  }
}

bool
DeepLearningSegmentationModel::GetServerStatusValue(dls_model::ConnectionStatus &value)
{
  value = MergeStatuses();
  return true;
}

bool
DeepLearningSegmentationModel::GetServerIsConfiguredValue(bool &value)
{
  value = (m_ServerIndex >= 0 && m_ServerIndex < m_ServerProperties.size());
  return true;
}

bool
DeepLearningSegmentationModel::GetServerDisplayURLValue(std::string &value)
{
  if(m_ServerIndex >= 0 && m_ServerIndex < m_ServerProperties.size())
    value = m_ServerProperties[m_ServerIndex]->GetFullURL();
  else
    value = std::string();
  return true;
}

void
DeepLearningSegmentationModel::ProgressCallback(Object *source, const itk::EventObject &event)
{
  itk::ProcessObject *po = static_cast<itk::ProcessObject *>(source);
  if(po)
  {
    this->m_ServerProgressModel->SetValue(po->GetProgress());
    this->m_ServerProgressModel->SetDomain(NumericValueRange<double>(0,1,0.001));
    std::cout << "Progress: " << po->GetProgress() << std::endl;
  }
}

bool
DeepLearningSegmentationModel::GetServerValueAndRange(int &value, ServerDomain *domain)
{
  value = m_ServerIndex;
  if(domain)
    domain->SetWrappedVector(&m_ServerProperties);
  return true;
}

void
DeepLearningSegmentationModel::ResetConnection()
{
  // Reset the proxy URL
  SetProxyURL(std::string());

  // Forget the models listed by the previous server
  m_RemoteModelMetadata.clear();

  // Reset the statuses to default state
  SetNetworkStatus(dls_model::NetworkStatus());
  SetTunnelStatus(dls_model::TunnelStatus());
  SetLocalServerStatus(dls_model::LocalServerStatus());
}

void
DeepLearningSegmentationModel::SetServerValue(int value)
{
  // Check if the value is in range
  itkAssertOrThrowMacro(value == -1 || (value >= 0 && value < m_ServerProperties.size()),
                        "Incorrect value in DeepLearningSegmentationModel::SetServerValue");

  // Set the current server index
  m_ServerIndex = value;

  // Reset the session variables - we are starting over
  this->ForgetSession();

  // Reset the connection
  ResetConnection();

  // Fire some events
  m_ServerModel->InvokeEvent(ValueChangedEvent());
}

void
DeepLearningSegmentationModel::SetLocalServerDelegate(AbstractLocalDeepLearningServerDelegate *delegate)
{
  m_LocalServerDelegate = delegate;
}

void
DeepLearningSegmentationModel::SetParentModel(GlobalUIModel *parent)
{
  m_ParentModel = parent;
}

void
DeepLearningSegmentationModel::LoadPreferences(Registry &folder)
{
  // Clear the server list
  m_ServerProperties.clear();

  // Read the available server names
  auto &server_folder = folder.Folder("Servers");
  for (int k = 0; k < server_folder["ArraySize"][0]; k++)
  {
    Registry &f = server_folder.Folder(server_folder.Key("Element[%d]", k));
    SmartPtr<DeepLearningServerPropertiesModel> spm = DeepLearningServerPropertiesModel::New();
    spm->ReadFromRegistry(f);
    m_ServerProperties.push_back(spm);
  }

  // Read the active server index
  int server_index = folder["ActiveServerIndex"][0];
  if(server_index < 0 || server_index >= m_ServerProperties.size())
    server_index = m_ServerProperties.size() ? 0 : -1;

  // Set the current server - and all that goes with that
  m_ServerModel->SetValue(server_index);

  // Not only the value, but the domain has changed
  m_ServerModel->InvokeEvent(DomainChangedEvent());
}

void
DeepLearningSegmentationModel::SavePreferences(Registry &folder)
{
  // Clear the list of servers
  auto &server_folder = folder.Folder("Servers");
  server_folder.Clear();

  // Write each server
  server_folder["ArraySize"] << m_ServerProperties.size();
  for(int k = 0; k < m_ServerProperties.size(); k++)
  {
    Registry &f = server_folder.Folder(server_folder.Key("Element[%d]", k));
    m_ServerProperties[k]->WriteToRegistry(f);
  }

  // Write the selected server
  folder["ActiveServerIndex"] << m_ServerIndex;
}

DeepLearningServerPropertiesModel *
DeepLearningSegmentationModel::GetServerProperties()
{
  return m_ServerIndex >= 0 && m_ServerIndex < m_ServerProperties.size()
           ? m_ServerProperties[m_ServerIndex]
           : nullptr;
}

void
DeepLearningSegmentationModel::UpdateServerProperties(DeepLearningServerPropertiesModel *model,
                                                      bool add_as_new)
{
  itkAssertOrThrowMacro(
    add_as_new || (m_ServerIndex >= 0 && m_ServerIndex < m_ServerProperties.size()),
    "Incorrect state in DeepLearningSegmentationModel::UpdateServerProperties");

  if (add_as_new)
  {
    m_ServerProperties.push_back(model);
    SetServerValue(m_ServerProperties.size() - 1);
  }
  else
  {
    m_ServerProperties[m_ServerIndex] = model;
    SetServerValue(m_ServerIndex);
  }

  m_ServerModel->InvokeEvent(DomainChangedEvent());
}

void
DeepLearningSegmentationModel::DeleteCurrentServer()
{
  itkAssertOrThrowMacro(
    m_ServerIndex >= 0 && m_ServerIndex < m_ServerProperties.size(),
    "Incorrect state in DeepLearningSegmentationModel::DeleteCurrentServer");

  // Remove the properties
  m_ServerProperties.erase(m_ServerProperties.begin() + m_ServerIndex);
  if(m_ServerIndex >= m_ServerProperties.size())
    m_ServerIndex = m_ServerProperties.size() - 1;

  // Update the server
  SetServerValue(m_ServerIndex);

  m_ServerModel->InvokeEvent(DomainChangedEvent());
}

void
DeepLearningSegmentationModel::StartLocalServerIfNeeded()
{
  itkAssertOrThrowMacro(m_LocalServerDelegate, "DeepLearningSegmentationModel::StartLocalServerIfNeeded called without a delegate assigned");
  int port = m_LocalServerDelegate->StartServerIfNeeded(this->GetServerProperties());
  if(port > 0)
  {
    m_LocalPortNumber = port;
    this->SetLocalServerStatus(dls_model::LocalServerStatus(dls_model::LOCAL_SERVER_STARTING));
  }
  else if(port < 0)
  {
    m_LocalPortNumber = -1;
    this->SetLocalServerStatus(dls_model::LocalServerStatus(dls_model::LOCAL_SERVER_FAILED));
  }
}

// Parse the numeric parts of a version string, e.g., "0.1.4" -> {0, 1, 4}.
// Trailing non-digits in a part are ignored, and parsing stops at the first
// part that does not start with a digit, so that development and pre-release
// versions ("0.1.4.dev1", "0.2.0rc1") are accepted.
static std::vector<int>
parse_version(const std::string &v)
{
  std::vector<int>  parts;
  std::stringstream ss(v);
  std::string       item;
  while (std::getline(ss, item, '.'))
  {
    size_t n_digits = 0;
    while (n_digits < item.size() && isdigit((unsigned char) item[n_digits]))
      n_digits++;
    if (n_digits == 0 || n_digits > 9)
      break;
    parts.push_back(std::stoi(item.substr(0, n_digits)));
  }
  return parts;
}

static int
compare_versions(const std::string &a, const std::string &b)
{
  std::vector<int> A = parse_version(a);
  std::vector<int> B = parse_version(b);

  size_t n = std::max(A.size(), B.size());
  A.resize(n, 0);
  B.resize(n, 0);

  for (size_t i = 0; i < n; ++i)
  {
    if (A[i] < B[i])
      return -1;
    if (A[i] > B[i])
      return 1;
  }
  return 0;
}

// Returns true if version >= min_required.
bool
version_meets_min(const std::string &version, const std::string &min_required)
{
  return compare_versions(version, min_required) >= 0;
}


DeepLearningSegmentationModel::StatusCheckRequest
DeepLearningSegmentationModel::GetStatusCheckRequest()
{
  StatusCheckRequest request;
  auto *sp = this->GetServerProperties();
  if (sp)
  {
    request.has_server = true;
    request.hash = sp->GetHash();
    request.tunnel_missing = sp->GetUseSSHTunnel() && GetProxyURL().empty();
    request.url = GetActualServerURL();
  }
  return request;
}

DeepLearningSegmentationModel::StatusCheck
DeepLearningSegmentationModel::AsyncCheckStatus(const StatusCheckRequest &request)
{
  std::lock_guard<std::mutex> guard(m_Mutex); // Prevent two threads doing IO at once

  StatusCheck result;
  dls_model::NetworkStatus &response = result.status;

  // Check if URL has been set
  if (!request.has_server)
  {
    return result;
  }

  // Check if the proxy has been set up for an SSH connection
  if (request.tunnel_missing)
  {
    response.status = dls_model::NETWORK_NOT_CONNECTED;
    response.message = "SSH tunnel has not been configured";
  }
  else
  {
    try
    {
      RESTClientType cli(m_RESTSharedData);
      const std::string &url = request.url;
      cli.SetServerURL(url.c_str());
      bool status = cli.Get("status");
      if (!status)
      {
        response.status = dls_model::NETWORK_NOT_CONNECTED;
        response.message = cli.GetErrorString();

        // Special handling for ngrok server responses
        std::regex re_ngrok(R"(ngrok.*app)", std::regex::icase);
        if(std::regex_search(url, re_ngrok))
        {
          std::regex noscriptRegex(R"(<noscript>(.*?)</noscript>)", std::regex::icase);
          std::smatch match;
          if (std::regex_search(response.message, match, noscriptRegex) && match.size() > 1)
            response.message = match[1].str();
        }
      }
      else
      {
        Json::Reader json_reader;
        Json::Value  root;
        bool         has_version = json_reader.parse(cli.GetOutput(), root, false) &&
                           root.isObject() && root["version"].isString() &&
                           parse_version(root["version"].asString()).size() > 0;
        if (!has_version)
        {
          // Something answered, but it is not a server we can talk to
          response.status = dls_model::NETWORK_NOT_CONNECTED;
          response.message = "the server did not report a valid version number. "
                             "Is this an ITK-SNAP deep learning server?";
        }
        else
        {
          // Check the version against minimum version. The server must also
          // speak the v3 API, which development versions of 0.1.7 don't
          auto version = root["version"].asString();
          bool has_v3 = false;
          for (const auto &v : root["api_versions"])
            has_v3 |= v.isInt() && v.asInt() == 3;
          if(version_meets_min(version, MINIMUM_SERVER_VERSION) && has_v3)
          {
            // Get the list of models here, so that the GUI thread never has
            // to wait on the network for it
            result.pipelines = FetchRemotePipelines(cli);
            response.status = dls_model::NETWORK_CONNECTED_COMPATIBLE;
            response.message = version;
          }
          else
          {
            response.status = dls_model::NETWORK_CONNECTED_INCOMPATIBLE;
            response.message = version;
          }
        }
      }
    }
    catch (std::exception &exc)
    {
      // This runs on a worker thread, so no exception may escape. This also
      // catches errors from the JSON library and the standard library.
      // TODO: this is a bad workaround the fact that we don't know when the local
      response.status = dls_model::NETWORK_NOT_CONNECTED;
      response.message = exc.what();
      result.pipelines.clear();
    }
  }

  result.hash = request.hash;
  return result;
}

void
DeepLearningSegmentationModel::ApplyStatusCheckResponse(const StatusCheck &result)
{
  std::string hash = m_ServerIndex < 0 ? std::string() : m_ServerProperties[m_ServerIndex]->GetHash();
  if(hash != result.hash)
    return;

  // Update the list of models before the status, so that listeners of the
  // status see the current list
  bool pipelines_changed = (m_RemoteModelMetadata != result.pipelines);
  m_RemoteModelMetadata = result.pipelines;

  if(this->GetNetworkStatus() != result.status)
    this->SetNetworkStatus(result.status);
  else if(pipelines_changed)
    m_NetworkStatusModel->InvokeEvent(ValueChangedEvent());
}

std::map<std::string, dls_model::RemoteModelMetadata>
DeepLearningSegmentationModel::GetRemotePipelines()
{
  if(this->GetServerStatus().status != dls_model::CONN_CONNECTED)
    return std::map<std::string, dls_model::RemoteModelMetadata>();

  return m_RemoteModelMetadata;
}

const dls_model::RemoteModelMetadata *
DeepLearningSegmentationModel::FindRemoteModelMetadata(const std::string &id)
{
  if(this->GetServerStatus().status != dls_model::CONN_CONNECTED)
    return nullptr;

  auto it = m_RemoteModelMetadata.find(id);
  return it == m_RemoteModelMetadata.end() ? nullptr : &it->second;
}

std::map<std::string, dls_model::RemoteModelMetadata>
DeepLearningSegmentationModel::FetchRemotePipelines(RESTClientType &cli)
{
  if(!cli.Get("v3/models"))
    throw IRISException("Error requesting list of models from DLS server: %s", cli.GetErrorString());

  return ParseRemotePipelines(cli.GetOutput());
}

std::map<std::string, dls_model::RemoteModelMetadata>
DeepLearningSegmentationModel::ParseRemotePipelines(const std::string &json)
{
  std::map<std::string, dls_model::RemoteModelMetadata> pipelines;
  Json::Reader json_reader;
  Json::Value root;
  if(!json_reader.parse(json, root, false) || !root.isObject())
    throw IRISException("Error requesting list of models from DLS server; unexpected return value: '%s'", json.c_str());

  const Json::Value models_list = root["models"];
  int order = 0;
  for(auto m : models_list)
  {
    dls_model::RemoteModelMetadata md;
    md.order = order++;

    // Read model id
    auto model_id = m["id"].asString();

    // Read model dimensionality
    md.dimensions = m["dimensions"].asInt();

    // Read number of channels supported
    for(auto chan : m["channels"])
    {
      int nchan = chan.asInt();
      md.channels.insert(nchan);
    }

    md.supports_restore = m.get("restore_state", false).asBool();

    for(auto inter : m["interactions"])
    {
      auto itype = inter.asString();
      if(itype == "point")
        md.supports_point = true;
      if(itype == "box")
        md.supports_box = true;
      if(itype == "lasso")
        md.supports_lasso = true;
      if(itype == "scribble")
        md.supports_scribble = true;
    }

    // The information card. It is not there with servers before itksnap-dls
    // 0.1.8, and a server leaves out what it doesn't know
    const Json::Value info = m["info"];
    auto field = [&info](const char *key) {
      return info.isObject() && info[key].isString() ? info[key].asString() : std::string();
    };
    md.name = field("name");
    md.version = field("version");
    md.url = field("url");
    md.citation = field("citation");
    md.license = field("license");

    pipelines[model_id] = md;
  }
  return pipelines;
}

std::vector<std::string>
DeepLearningSegmentationModel::GetRemotePipelineIdsInServerOrder()
{
  auto pipelines = this->GetRemotePipelines();
  std::vector<std::string> ids;
  for(auto &it : pipelines)
    ids.push_back(it.first);

  std::stable_sort(ids.begin(), ids.end(), [&pipelines](const std::string &a, const std::string &b) {
    return pipelines[a].order < pipelines[b].order;
  });
  return ids;
}

bool
DeepLearningSegmentationModel::GetModelCardIdValueAndRange(std::string &value, ModelCardDomain *domain)
{
  auto ids = this->GetRemotePipelineIdsInServerOrder();
  if(ids.empty())
    return false;

  // The model that was chosen, or the first one if the server doesn't have it
  value = std::find(ids.begin(), ids.end(), m_ModelCardId) != ids.end() ? m_ModelCardId : ids.front();

  // The models are listed under their names. A server that sends no card
  // (before itksnap-dls 0.1.8) has just the ids
  if(domain)
  {
    ModelCardDomain models;
    for(auto &id : ids)
    {
      auto *md = this->FindRemoteModelMetadata(id);
      models.push_back(id, md && !md->name.empty() ? md->name : id);
    }
    *domain = models;
  }
  return true;
}

void
DeepLearningSegmentationModel::SetModelCardIdValue(std::string value)
{
  m_ModelCardId = value;
  m_ModelCardIdModel->InvokeEvent(ValueChangedEvent());
}

const dls_model::RemoteModelMetadata *
DeepLearningSegmentationModel::GetModelCardMetadata()
{
  std::string id;
  return GetModelCardIdValueAndRange(id, nullptr) ? this->FindRemoteModelMetadata(id) : nullptr;
}

// A field of the card is not valid when there is nothing to show: no model, or
// a model whose server didn't send that field
bool
DeepLearningSegmentationModel::GetModelCardVersionValue(std::string &value)
{
  auto *md = this->GetModelCardMetadata();
  value = md ? md->version : std::string();
  return !value.empty();
}

bool
DeepLearningSegmentationModel::GetModelCardPromptsValue(std::string &value)
{
  // The prompts are not part of the card: they are what the server says the
  // model can do, so they are there with every server. Boxes are left out,
  // because there is no box prompt in ITK-SNAP or in the server yet, even
  // though nnInteractive is listed with them
  value.clear();
  if(auto *md = this->GetModelCardMetadata())
  {
    for(auto &[name, supported] : { std::make_pair("point", md->supports_point),
                                    std::make_pair("lasso", md->supports_lasso),
                                    std::make_pair("scribble", md->supports_scribble) })
      if(supported)
        value += (value.empty() ? "" : ",") + std::string(name);
  }
  return !value.empty();
}

bool
DeepLearningSegmentationModel::GetModelCardURLValue(std::string &value)
{
  auto *md = this->GetModelCardMetadata();
  value = md ? md->url : std::string();
  return !value.empty();
}

bool
DeepLearningSegmentationModel::GetModelCardCitationValue(std::string &value)
{
  auto *md = this->GetModelCardMetadata();
  value = md ? md->citation : std::string();
  return !value.empty();
}

bool
DeepLearningSegmentationModel::GetModelCardLicenseValue(std::string &value)
{
  auto *md = this->GetModelCardMetadata();
  value = md ? md->license : std::string();
  return !value.empty();
}

void
DeepLearningSegmentationModel::Prepare(const std::string &model_id, ImageWrapperBase *layer, int view)
{
  if (!layer || model_id.empty())
    throw IRISException("The AI brush has no image or deep learning model to work with");

  std::lock_guard<std::mutex> guard(m_Mutex); // Prevent two threads doing IO at once

  // Show that we are waiting for the server (a wait cursor in the GUI)
  BusyGuard waiting(m_ProgressDelegate);
  
  RESTClientType cli(m_RESTSharedData);
  cli.SetServerURL(GetActualServerURL().c_str());

  // The model has to exist
  auto &model_metadata = GetRemoteModelMetadata(model_id);

  // If there is an active session and the user wants to use a new model, release active session
  if(m_ActiveSession.size() && m_ActiveSessionModel != model_id)
  {
    ProgressTaskGuard task_tracker(m_ProgressDelegate,
                                   SNAP_TRANSLATE_NOOP("ProgressTask", "Ending prior session"));
    cli.Delete("v3/sessions/%s", m_ActiveSession.c_str());
    this->ForgetSession();
  }

  // Check if we have an open session with the server, if not establish it
  if(m_ActiveSession.size() == 0)
  {
    ProgressTaskGuard task_tracker(m_ProgressDelegate,
                                   SNAP_TRANSLATE_NOOP("ProgressTask", "Creating DLS session"));
    cli.SetProgressCallback(&task_tracker, &ProgressTaskGuard::ProgressCallback);
    Clock::time_point t0, t1;
    t0 = Clock::now();
    Json::Value request(Json::objectValue);
    request["model"] = model_id;
    cli.SetRequestHeader("Content-Type", "application/json");
    bool rc = cli.Post("v3/sessions", "%s", Json::FastWriter().write(request).c_str());
    cli.ClearRequestHeaders();
    cli.RemoveProgressCallback();
    this->CheckReply(cli, rc, "Error creating session on DLS server");
    t1 = Clock::now();

    Json::Reader json_reader;
    Json::Value root;
    if(json_reader.parse(cli.GetOutput(), root, false) && root.isObject() && root["session_id"].isString())
    {
      m_ActiveSession = root["session_id"].asString();
      m_ActiveSessionModel = model_id;
      m_RemoteImageViewHash = 0;
      m_ServerStateGeneration++;
    }
    else
      throw IRISException("Error creating session on DLS server: unexpected return value '%s'", cli.GetOutput());

    std::cout << "Initialize session time: "
              << std::chrono::duration_cast<std::chrono::milliseconds>(t1 - t0).count() << " ms "
              << std::endl;
  }

  // Send the current image to the server
  auto *driver = m_ParentModel->GetDriver();
  unsigned int tp = driver->GetCursorTimePoint();

  // The layer we apply segmentation to should be chosen depending on what number of
  // channels the model supports, and the current display mode of the layer.
  auto *policy = dynamic_cast<AbstractMultiChannelDisplayMappingPolicy *>(layer->GetDisplayMapping());
  ImageWrapperBase *actual_layer = layer;
  if(!layer->IsScalar())
  {
    if(policy->GetDisplayMode().UseRGB && model_metadata.supports_channels(3))
      actual_layer = layer;
    else
      actual_layer = layer->GetDefaultScalarRepresentation();
  }

  // Generate a hash that describes the parameters of the image or image region that we
  // would be sending to the server, without actually generating the image (not to waste
  // time). Clicks and results are on the grid of the active segmentation (the reference
  // space), so the image sent depends on it too.
  auto *ref_wrapper = driver->GetCurrentImageData()->GetReferenceSpaceWrapper();
  size_t rview_hash = std::hash<unsigned long>{}(actual_layer->GetUniqueId());
  rview_hash ^= std::hash<unsigned int>{}(actual_layer->GetTimePointIndex());
  rview_hash ^= std::hash<unsigned long>{}(ref_wrapper->GetUniqueId()) << 1;
  if(model_metadata.dimensions == 2)
  {
    auto zpos = layer->MapImageCIndexToSliceCIndex(view, to_double(driver->GetCursorPosition()))[2];
    rview_hash ^= std::hash<unsigned int>{}(view);
    rview_hash ^= std::hash<double>{}(zpos);
  }

  // If the parameters changed, we need to send the image to the server
  if(rview_hash != m_RemoteImageViewHash)
  {
    ProgressTaskGuard task_tracker(
      m_ProgressDelegate, SNAP_TRANSLATE_NOOP("ProgressTask", "Uploading image to DLS"), true);

    // Keep track of elapsed time
    Clock::time_point t0, t1, t2, t3, t4, t5;
    t0 = Clock::now();

    // Create a Mime packet to send to the server
    RESTMultipartData mpd;
    std::string gzip_buffer;

    // What we send to the server depends on image dimensionality
    if(model_metadata.dimensions == 3)
    {
      // The server works in the voxel space of the image we send, while the clicks we
      // send and the segmentation it returns are on the grid of the active segmentation
      // (the reference space). If the image is on a different grid, send a copy of it
      // resampled onto the reference space.
      SmartPtr<ImageWrapperBase> resampled;
      ImageWrapperBase *src_layer = actual_layer;

      // Resampling works on concrete images, so a scalar representation (e.g. one
      // channel of a multi-channel image) is resampled via the image it belongs to
      ImageWrapperBase *concrete =
        actual_layer->GetParentWrapper() ? actual_layer->GetParentWrapper() : actual_layer;
      if(!concrete->ImageSpaceMatchesReferenceSpace())
      {
        SNAPSegmentationROISettings roi;
        roi.SetROI(driver->GetCurrentImageData()->GetReferenceSpaceImageRegion());
        roi.SetInterpolationMethod(TRILINEAR);
        resampled = concrete->ExtractROI(roi, nullptr);
        src_layer = resampled;

        // Pick the same scalar representation from the resampled image
        if(concrete != actual_layer)
        {
          auto *vec_concrete = dynamic_cast<VectorImageWrapperBase *>(concrete);
          auto *vec_resampled = dynamic_cast<VectorImageWrapperBase *>(resampled.GetPointer());
          ScalarRepresentation rep_type;
          int rep_index;
          if(!vec_concrete || !vec_resampled ||
             !vec_concrete->FindScalarRepresentation(actual_layer, rep_type, rep_index))
            throw IRISException("Unable to resample the image for the DLS server");
          src_layer = vec_resampled->GetScalarRepresentation(rep_type, rep_index);
        }
      }

      // Send complete image content. Check if the model accepts multi-dimensional content
      if(src_layer->IsScalar())
      {
        auto *fsrc = src_layer->CreateCastToFloatVectorPipeline("DLSExport");
        t1 = Clock::now();
        EncodeImage(mpd, fsrc, gzip_buffer);
        t2 = Clock::now();
      }
      else
      {
        auto *fsrc = src_layer->CreateCastToFloatPipeline("DLSExport");
        t1 = Clock::now();
        EncodeImage(mpd, fsrc, gzip_buffer);
        t2 = Clock::now();
      }
      src_layer->ReleaseInternalPipeline("DLSExport");
    }
    else if(model_metadata.dimensions == 2)
    {
      // We need to extract a slice along the current dimension
      auto di = DisplaySliceIndex(view, DISPLAY_SLICE_MAIN);
      if(actual_layer->IsScalar())
      {
        auto *fsrc = actual_layer->CreateCastToFloatSlicePipeline("DLSExport", di);
        t1 = Clock::now();
        EncodeImage(mpd, fsrc, gzip_buffer);
        t2 = Clock::now();
      }
      else
      {
        auto *fsrc = actual_layer->CreateCastToFloatVectorSlicePipeline("DLSExport", di);
        t1 = Clock::now();
        EncodeImage(mpd, fsrc, gzip_buffer);
        t2 = Clock::now();
      }
      actual_layer->ReleaseInternalPipeline("DLSExport", di);
    }

    /*
    // Create a command for progress reporting
    auto *pdel = m_ParentModel->GetProgressReporterDelegate();
    pdel->Show("Uploading image to server...");
    SmartPtr<itk::Command> cmd_progress = pdel->CreateCommand();
    SmartPtr<AllPurposeProgressAccumulator> accum = AllPurposeProgressAccumulator::New();
    accum->AddObserver(itk::ProgressEvent(), cmd_progress);
    void *transfer_progress_src = accum->RegisterGenericSource(1, 1.0);

    // Write the image in NIFTI format to a temporary location
    cli.SetProgressCallback(transfer_progress_src, AllPurposeProgressAccumulator::GenericProgressCallback);
    */
    cli.SetProgressCallback(&task_tracker, &ProgressTaskGuard::ProgressCallback);

    t3 = Clock::now();
    bool rc = cli.PostMultipart("v3/sessions/%s/image", &mpd, m_ActiveSession.c_str());
    this->CheckReply(cli, rc, "Error uploading image to DLS server");
    t4 = Clock::now();

    // Hide the progress reporter
    // pdel->Hide();

    // Free wasted memory
    // accum->UnregisterAllSources();

    std::cout << "Pipeline time: "
              << std::chrono::duration_cast<std::chrono::milliseconds>(t1 - t0).count() << " ms "
              << std::endl;

    std::cout << "Compression time: "
              << std::chrono::duration_cast<std::chrono::milliseconds>(t3 - t2).count() << " ms "
              << std::endl;

    std::cout << "Server time: "
              << std::chrono::duration_cast<std::chrono::milliseconds>(t4 - t3).count() << " ms "
              << std::endl;

    m_RemoteImageViewHash = rview_hash;
    m_ServerStateGeneration++;
  }

  // A 2D model's clicks and results are in the slice of this view
  m_SessionView = view;
}

std::string
DeepLearningSegmentationModel::GetActualServerURL()
{
  if(m_ServerIndex < 0)
    return std::string();

  auto sp = m_ServerProperties[m_ServerIndex];

  if (!sp->GetRemoteConnection())
  {
    if (m_LocalPortNumber >= 0)
    {
      std::ostringstream oss;
      oss << "http://localhost:";
      oss << m_LocalPortNumber;
      return oss.str();
    }
    else
      return std::string();
  }

  if(sp->GetUseSSHTunnel())
    return GetProxyURL();
  else
    return sp->GetFullURL();
}


void
DeepLearningSegmentationModel::CheckReply(RESTClientType &cli, bool rc, const char *what)
{
  if (rc)
    return;

  // The server's message is in "detail". It is usually a string, but for a
  // malformed request it is a list of what was wrong
  std::string detail;
  Json::Reader json_reader;
  Json::Value  root;
  if (json_reader.parse(cli.GetOutput(), root, false) && root.isObject() && root.isMember("detail"))
    detail = root["detail"].isString() ? root["detail"].asString() : Json::FastWriter().write(root["detail"]);

  if (cli.GetHTTPCode() == 404 && detail == "Invalid session")
  {
    // The server ends sessions when it has too many; forget ours, so that the
    // next request starts a new one and sends the image again
    this->ForgetSession();
    throw SessionLostException();
  }
  throw IRISException("%s: %s", what, detail.size() ? detail.c_str() : cli.GetErrorString());
}

void
DeepLearningSegmentationModel::ForgetSession()
{
  m_ActiveSession.clear();
  m_ActiveSessionModel.clear();
  m_RemoteImageViewHash = 0;
  m_ServerStateGeneration++;
}

itk::ImageRegion<3>
DeepLearningSegmentationModel::GetSegmentationRegion()
{
  auto *seg = m_ParentModel->GetDriver()->GetSelectedSegmentationLayer();
  if (!seg)
    throw IRISException("There is no segmentation for the deep learning model to work on");
  return seg->GetImageBase()->GetBufferedRegion();
}

DLSMask
DeepLearningSegmentationModel::Interact(const Prompt &prompt)
{
  // A 2D model works on the slice sent by Prepare, and it only takes clicks,
  // because scribbles and lassos are sent as 3D masks
  auto region = this->GetSegmentationRegion();
  auto *seg = m_ParentModel->GetDriver()->GetSelectedSegmentationLayer();
  bool is_2d = this->GetRemoteModelMetadata(m_ActiveSessionModel).dimensions == 2;
  if (is_2d && prompt.type != Prompt::POINT)
    throw IRISException("The deep learning model %s does not support this interaction, "
                        "because it is not a 3D model.", m_ActiveSessionModel.c_str());

  std::lock_guard<std::mutex> guard(m_Mutex); // Prevent two threads doing IO at once
  BusyGuard waiting(m_ProgressDelegate);

  RESTClientType cli(m_RESTSharedData);
  cli.SetServerURL(GetActualServerURL().c_str());
  ProgressTaskGuard task_tracker(m_ProgressDelegate,
                                 prompt.type == Prompt::POINT
                                   ? SNAP_TRANSLATE_NOOP("ProgressTask", "Performing point interaction")
                                 : prompt.type == Prompt::LASSO
                                   ? SNAP_TRANSLATE_NOOP("ProgressTask", "Performing lasso interaction")
                                   : SNAP_TRANSLATE_NOOP("ProgressTask", "Performing scribble interaction"));
  cli.SetProgressCallback(&task_tracker, &ProgressTaskGuard::ProgressCallback);

  bool rc;
  std::string storage;
  if (prompt.type == Prompt::POINT)
  {
    // The voxel, or for a 2D model, the pixel of the slice that it is in
    std::vector<int> point = { prompt.point[0], prompt.point[1], prompt.point[2] };
    if (is_2d)
    {
      Vector3i spos = to_int(seg->MapImageCIndexToSliceCIndex(m_SessionView, to_double(prompt.point) + Vector3d(0.5)));
      point = { spos[0], spos[1] };
    }
    rc = PostPoint(cli, m_ActiveSession, point, prompt.foreground);
  }
  else
  {
    rc = PostMaskInteraction(cli, m_ActiveSession, PromptKind(prompt.type), prompt.mask, region, prompt.foreground,
                             storage);
  }
  cli.RemoveProgressCallback();

  // Whatever the reply is, the server's state may have changed
  m_ServerStateGeneration++;
  this->CheckReply(cli, rc, "Error sending the interaction to the deep learning server");

  // The mask, on the grid of the segmentation
  Json::Reader json_reader;
  Json::Value  root;
  if (!json_reader.parse(cli.GetOutput(), root, false))
    throw IRISException("The deep learning server returned an unexpected reply");
  return is_2d ? DecodeSliceMask(root, seg, m_SessionView, to_double(m_ParentModel->GetDriver()->GetCursorPosition()))
               : DecodeMaskRuns(root, region);
}

void
DeepLearningSegmentationModel::Reset()
{
  std::lock_guard<std::mutex> guard(m_Mutex);
  RESTClientType cli(m_RESTSharedData);
  cli.SetServerURL(GetActualServerURL().c_str());
  bool rc = cli.Post("v3/sessions/%s/reset", "", m_ActiveSession.c_str());
  m_ServerStateGeneration++;
  this->CheckReply(cli, rc, "Error resetting the deep learning server");
}

void
DeepLearningSegmentationModel::RestoreState(const DLSMask &mask, const std::vector<Prompt> &prompts)
{
  // The session was set up by Prepare, so its model is the one to check
  if (!this->GetRemoteModelMetadata(m_ActiveSessionModel).supports_restore)
    throw IRISException("The deep learning server can't restore the state of model %s. "
                        "Please update the server (itksnap-dls %s or newer).",
                        m_ActiveSessionModel.c_str(), MINIMUM_SERVER_VERSION);

  auto region = this->GetSegmentationRegion();
  std::lock_guard<std::mutex> guard(m_Mutex);
  BusyGuard waiting(m_ProgressDelegate);

  // The mask (an empty one if there is none), the prompts, and a mask for each
  // scribble or lasso, in a form field that the prompt names. The form keeps
  // pointers to the encoded masks, so they live in a list until the request
  // is sent
  RESTMultipartData mpd;
  std::list<std::string> storage;
  storage.emplace_back();
  AddMask(mpd, "mask", mask, region, storage.back());

  Json::Value list(Json::arrayValue);
  for (size_t i = 0; i < prompts.size(); i++)
  {
    const Prompt &p = prompts[i];
    Json::Value jp(Json::objectValue);
    jp["foreground"] = p.foreground;
    jp["type"] = PromptKind(p.type);
    if (p.type == Prompt::POINT)
    {
      jp["point"] = Json::Value(Json::arrayValue);
      for (unsigned int d = 0; d < 3; d++)
        jp["point"].append(p.point[d]);
    }
    else
    {
      std::string field = "mask" + std::to_string(i);
      jp["mask"] = field;
      storage.emplace_back();
      AddMask(mpd, field.c_str(), p.mask, region, storage.back());
    }
    list.append(jp);
  }
  Json::FastWriter writer;
  mpd.addString("prompts", "application/json", writer.write(list));

  RESTClientType cli(m_RESTSharedData);
  cli.SetServerURL(GetActualServerURL().c_str());
  bool rc = cli.PostMultipart("v3/sessions/%s/restore", &mpd, m_ActiveSession.c_str());
  m_ServerStateGeneration++;
  this->CheckReply(cli, rc, "Error restoring the state of the deep learning server");
}

const dls_model::RemoteModelMetadata &
DeepLearningSegmentationModel::GetRemoteModelMetadata(const std::string &model_id)
{
  auto it_mm = m_RemoteModelMetadata.find(model_id);
  if(it_mm == m_RemoteModelMetadata.end())
    throw IRISException("Requested model %s is not present on the server", model_id.c_str());
  return it_mm->second;
}

void
DeepLearningServerPropertiesModel::AddKnownLocalPythonExePath(const std::string exepath)
{
  m_LocalPythonExeDomain[exepath] = exepath;
  if(m_LocalPythonExePathInternalModel->GetValue().empty())
    m_LocalPythonExePathInternalModel->SetValue(exepath);

  m_LocalPythonExePathModel->InvokeEvent(DomainChangedEvent());
  m_LocalPythonExePathModel->InvokeEvent(ValueChangedEvent());
}

bool
DeepLearningServerPropertiesModel::GetFullURLValue(std::string &value)
{
  if(GetHostname().size() > 0 && GetPort() > 0)
  {
    std::string method = GetPort() == 443 ? "https" : "http";
    char buffer[256];
    snprintf(buffer, 256, "%s://%s:%d", method.c_str(), GetHostname().c_str(), GetPort());
    value = buffer;
    return true;
  }
  else
  {
    value = "";
    return false;
  }
}

bool
DeepLearningServerPropertiesModel::GetDisplayNameValue(std::string &value)
{
  if(GetNickname().size())
  {
    value = GetNickname();
  }
  else if(GetRemoteConnection())
  {
    value = GetFullURL();
  }
  else
  {
    value = GetLocalPythonVEnvPath();
  }
  return true;
}

bool
DeepLearningServerPropertiesModel::GetLocalPythonExePathValueAndRange(std::string     &value,
                                                                      PythonExeDomain *domain)
{
  bool retval = m_LocalPythonExePathInternalModel->GetValueAndDomain(value, nullptr);
  if(!retval || value.empty())
    return false;

  // Make sure that the current value is part of the domain
  if(m_LocalPythonExeDomain.find(value) == m_LocalPythonExeDomain.end())
  {
    m_LocalPythonExeDomain[value] = value;
    m_LocalPythonExePathModel->InvokeEvent(DomainChangedEvent());
  }

  if(domain)
    *domain = m_LocalPythonExeDomain;

  return retval;
}

void
DeepLearningServerPropertiesModel::SetLocalPythonExePathValue(std::string value)
{
  m_LocalPythonExePathInternalModel->SetValue(value);
  if(!value.empty())
  {
    m_LocalPythonExeDomain[value] = value;
    m_LocalPythonExePathModel->InvokeEvent(DomainChangedEvent());
  }
}


string
DeepLearningServerPropertiesModel::GetHash() const
{
  std::ostringstream oss;

  // Complete code below to use all fields in this class
  oss << this->GetHostname() << this->GetPort() << this->GetUseSSHTunnel()
      << this->GetSSHUsername() << this->GetSSHPrivateKeyFile() << this->GetRemoteConnection()
      << this->GetLocalPythonVEnvPath();

  char hex_code[33];
  hex_code[32] = 0;
  itksysMD5 *md5 = itksysMD5_New();
  itksysMD5_Initialize(md5);
  itksysMD5_Append(md5, (unsigned char *) oss.str().c_str(), oss.str().size());
  itksysMD5_FinalizeHex(md5, hex_code);
  itksysMD5_Delete(md5);

  return std::string(hex_code);
}

DeepLearningServerPropertiesModel::DeepLearningServerPropertiesModel()
{
  m_NicknameModel = NewSimpleProperty("Nickname", std::string());
  m_RemoteConnectionModel = NewSimpleProperty("RemoteConnection", false);
  m_HostnameModel = NewSimpleProperty("Hostname", std::string());
  m_PortModel = NewSimpleProperty("Port", 8911);
  m_UseSSHTunnelModel = NewSimpleProperty("UseSSHTunnel", false);
  m_SSHUsernameModel = NewSimpleProperty("SSHUsername", std::string());
  m_SSHPrivateKeyFileModel = NewSimpleProperty("SSHPrivateKeyFile", std::string());
  m_LocalPythonExePathInternalModel = NewSimpleProperty("LocalPythonExePath", std::string());
  m_LocalPythonVEnvPathModel = NewSimpleProperty("LocalPythonVEnvPath", std::string());
  m_NoSSLVerifyModel = NewSimpleProperty("NoSSLVerify", false);

  m_FullURLModel = wrapGetterSetterPairAsProperty(this, &Self::GetFullURLValue);  
  m_FullURLModel->RebroadcastFromSourceProperty(m_HostnameModel);
  m_FullURLModel->RebroadcastFromSourceProperty(m_PortModel);

  m_DisplayNameModel = wrapGetterSetterPairAsProperty(this, &Self::GetDisplayNameValue);
  m_DisplayNameModel->RebroadcastFromSourceProperty(m_HostnameModel);
  m_DisplayNameModel->RebroadcastFromSourceProperty(m_PortModel);
  m_DisplayNameModel->RebroadcastFromSourceProperty(m_RemoteConnectionModel);
  m_DisplayNameModel->RebroadcastFromSourceProperty(m_NicknameModel);
  m_DisplayNameModel->RebroadcastFromSourceProperty(m_LocalPythonVEnvPathModel);

  m_LocalPythonExePathModel = wrapGetterSetterPairAsProperty(
    this, &Self::GetLocalPythonExePathValueAndRange, &Self::SetLocalPythonExePathValue);
  m_LocalPythonExePathModel->RebroadcastFromSourceProperty(m_LocalPythonExePathInternalModel);
}

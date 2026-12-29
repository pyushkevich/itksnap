#ifndef DEEPLEARNINGSEGMENTATIONCLIENT_H
#define DEEPLEARNINGSEGMENTATIONCLIENT_H

#include "AbstractPropertyContainerModel.h"
#include "MultiChannelDisplayMode.h"
#include "PropertyModel.h"
#include <tuple>
#include "Registry.h"
#include "itkCommand.h"
#include <mutex>
#include "AbstractProgressDelegate.h"
#include "AbstractDLSBackend.h"

class GlobalUIModel;
class ImageWrapperBase;
class LabelImageWrapper;
namespace itk {
template <unsigned int VDim> class ImageBase;
template <unsigned int VDim> class ImageRegion;
}

template <class ServerTraits> class RESTClient;
template <class ServerTraits> class RESTSharedData;
class DLSServerTraits;
class CURLSHCookieJar;

namespace dls_model {

enum NetworkStatusEnum
{
  NETWORK_NOT_CONNECTED = 0,
  NETWORK_CHECKING,
  NETWORK_CONNECTED_COMPATIBLE,
  NETWORK_CONNECTED_INCOMPATIBLE
};

enum TunnelStatusEnum
{
  TUNNEL_ESTABLISHING = 0,
  TUNNEL_FAILED,
  TUNNEL_CREATED
};

enum LocalServerStatusEnum
{
  LOCAL_SERVER_STARTING = 0,
  LOCAL_SERVER_FAILED,
  LOCAL_SERVER_ESTABLISHED
};

/** Status of the authorization */
enum ConnectionStatusEnum {
  CONN_NO_SERVER = 0,
  CONN_TUNNEL_ESTABLISHING,
  CONN_TUNNEL_FAILED,
  CONN_LOCAL_SERVER_STARTING,
  CONN_LOCAL_SERVER_FAILED,
  CONN_CHECKING,
  CONN_NOT_CONNECTED,
  CONN_INCOMPATIBLE,
  CONN_CONNECTED
};

/** Structure combining status with error/success states */
template <class TEnum>
struct Status
{
  TEnum       status;
  std::string message;

  bool operator!=(const Status<TEnum> &o) const
  {
    return status != o.status || message != o.message;
  }

  Status(TEnum       s = static_cast<TEnum>(0),
         std::string m = std::string())
    : status(s)
    , message(m)
  {}
};

using ConnectionStatus = Status<ConnectionStatusEnum>;
using NetworkStatus = Status<NetworkStatusEnum>;
using TunnelStatus = Status<TunnelStatusEnum>;
using LocalServerStatus = Status<LocalServerStatusEnum>;

/** Structure describing a remote model */
struct RemoteModelMetadata
{
  int dimensions = 0;
  std::set<unsigned int> channels;

  // Position of the model in the list returned by the server. Models are
  // listed in this order, and the first one is the default.
  int order = 0;
  bool supports_point = false, supports_box = false, supports_lasso = false, supports_scribble = false;

  // Whether the server can put the model's state back (restore_state), which
  // the AI brush's objects need for undo and redo
  bool supports_restore = false;

  // The model's information card, for showing to the user: its name, the
  // version of the model (for nnInteractive, of its weights), where to read
  // about it, how to cite it and the license of its weights. A server only
  // sends what it knows, so any of these may be empty
  std::string name, version, url, citation, license;

  // Check if the given number of channels is supported by the model
  bool supports_channels(unsigned int k) const
  {
    return channels.empty() || channels.find(k) != channels.end();
  }

  bool operator==(const RemoteModelMetadata &o) const
  {
    return dimensions == o.dimensions && channels == o.channels && order == o.order &&
           supports_point == o.supports_point && supports_box == o.supports_box &&
           supports_lasso == o.supports_lasso && supports_scribble == o.supports_scribble &&
           supports_restore == o.supports_restore && name == o.name && version == o.version &&
           url == o.url && citation == o.citation && license == o.license;
  }
};

/** Structure representing image data that has been sent to the remote server */
/*
struct RemoteImageView
{
  // ITK-SNAP unique layer ID
  unsigned long layer_id = 0u;

  // Timepoint
  unsigned int tp = 0u;

  // Slice axis and position (for 2D images)



  bool operator == (const RemoteImageView &o)
  {
    return std::tie(layer_id, tp, region) == std::tie(o.layer_id, o.tp, o.region);
  }

  bool operator != (const RemoteImageView &o)
  {
    return !(*this == o);
  }
};
*/

} // Namespace dls_model

/**
 * Properties of a deep learning extension server
 */
class DeepLearningServerPropertiesModel : public AbstractPropertyContainerModel
{
public:
  irisITKObjectMacro(DeepLearningServerPropertiesModel, AbstractPropertyContainerModel)

  irisSimplePropertyAccessMacro(Nickname, std::string)
  irisSimplePropertyAccessMacro(RemoteConnection, bool)
  irisSimplePropertyAccessMacro(Hostname, std::string)
  irisSimplePropertyAccessMacro(Port, int)
  irisSimplePropertyAccessMacro(UseSSHTunnel, bool)
  irisSimplePropertyAccessMacro(SSHUsername, std::string)
  irisSimplePropertyAccessMacro(SSHPrivateKeyFile, std::string)
  irisSimplePropertyAccessMacro(LocalPythonVEnvPath, std::string)
  irisSimplePropertyAccessMacro(NoSSLVerify, bool)

  irisSimplePropertyAccessMacro(FullURL, std::string)
  irisSimplePropertyAccessMacro(DisplayName, std::string)

  using PythonExeDomain = SimpleItemSetDomain<std::string, std::string>;
  using PythonExeModelType = AbstractPropertyModel<std::string, PythonExeDomain>;

  irisGenericPropertyAccessMacro(LocalPythonExePath, std::string, PythonExeDomain)

  virtual void AddKnownLocalPythonExePath(const std::string exepath);

  std::string GetHash() const;

protected:
  SmartPtr<ConcreteSimpleStringProperty> m_NicknameModel;
  SmartPtr<ConcreteSimpleBooleanProperty> m_RemoteConnectionModel;
  SmartPtr<ConcreteSimpleStringProperty> m_HostnameModel;
  SmartPtr<ConcreteSimpleIntProperty> m_PortModel;
  SmartPtr<ConcreteSimpleBooleanProperty> m_UseSSHTunnelModel;
  SmartPtr<AbstractSimpleStringProperty> m_FullURLModel;
  SmartPtr<AbstractSimpleStringProperty> m_DisplayNameModel;
  SmartPtr<ConcreteSimpleStringProperty> m_SSHUsernameModel;
  SmartPtr<ConcreteSimpleStringProperty> m_SSHPrivateKeyFileModel;
  SmartPtr<ConcreteSimpleStringProperty> m_LocalPythonExePathInternalModel;
  SmartPtr<ConcreteSimpleStringProperty> m_LocalPythonVEnvPathModel;
  SmartPtr<ConcreteSimpleBooleanProperty> m_NoSSLVerifyModel;

  // World-facing python exe model, with a domain.
  SmartPtr<PythonExeModelType> m_LocalPythonExePathModel;

  bool GetFullURLValue(std::string &value);
  bool GetDisplayNameValue(std::string &value);

  bool GetLocalPythonExePathValueAndRange(std::string &value, PythonExeDomain *domain);
  void SetLocalPythonExePathValue(std::string value);

  // The domain keeps track of known Python locations
  PythonExeDomain m_LocalPythonExeDomain;

  DeepLearningServerPropertiesModel();
};


/**
 * Abstract class defining what we require from a local DLS server running as a subprocess
 */
class AbstractLocalDeepLearningServerDelegate
{
public:
  /**
   * Start the local server, returning the port address on which the server will be running.
   * Returns port number, 0 or -1:
   *    0: server already running for this set of properties
   *   -1: failed to start server
   */
  virtual int StartServerIfNeeded(DeepLearningServerPropertiesModel *properties) = 0;
};


// Kept as a typedef for backwards compatibility with any out-of-tree code.
using DeepLearningSegmentationProgressDelegate = AbstractProgressDelegate;



class DeepLearningSegmentationModel : public AbstractModel, public AbstractDLSBackend
{
public:
  static const char *MINIMUM_SERVER_VERSION;

  using ServerDomain = STLVectorWrapperItemSetDomain<int, SmartPtr<DeepLearningServerPropertiesModel>>;
  using RegionType = itk::ImageRegion<3>;

  irisITKObjectMacro(DeepLearningSegmentationModel, AbstractModel)

  // A custom event fired when the server configuration changes
  itkEventMacro(ServerChangeEvent, IRISEvent)
  FIRES(ServerChangeEvent)

  /** Set the delegate that can launch/control local server */
  void SetLocalServerDelegate(AbstractLocalDeepLearningServerDelegate *delegate);

  void SetParentModel(GlobalUIModel *parent);
  GlobalUIModel *GetParentModel() const { return m_ParentModel; }

  /** Property model referring to the currently selected server */
  irisGenericPropertyAccessMacro(Server, int, ServerDomain)

  /**
   * Is the model active? This is a simple flag, when not active, we don't
   * nag the user.
   */
  irisSimplePropertyAccessMacro(IsActive, bool)

  /** Is there a current server */
  irisSimplePropertyAccessMacro(IsServerConfigured, bool)

  /** Status of the network connection */
  irisSimplePropertyAccessMacro(NetworkStatus, dls_model::NetworkStatus)

  /** Status of the network connection */
  irisSimplePropertyAccessMacro(TunnelStatus, dls_model::TunnelStatus)

  /** Status of the network connection */
  irisSimplePropertyAccessMacro(LocalServerStatus, dls_model::LocalServerStatus)

  /** Overall status of the server connection (derived from specific statuses) */
  irisSimplePropertyAccessMacro(ServerStatus, dls_model::ConnectionStatus)

  /** The actual hostname and port of the server - may be localhost if tunneling */
  irisSimplePropertyAccessMacro(ProxyURL, std::string)

  /** Display URL */
  irisSimplePropertyAccessMacro(ServerDisplayURL, std::string)

  /** Load preferences from registry */
  void LoadPreferences(Registry &folder);

  /** Write preferences to registry */
  void SavePreferences(Registry &folder);

  /** Get the properties for the current server */
  DeepLearningServerPropertiesModel *GetServerProperties();

  /** Update a server, either as new, or replacing the current server */
  void UpdateServerProperties(DeepLearningServerPropertiesModel *model, bool add_as_new);

  /** Delete the selected server */
  void DeleteCurrentServer();

  /**
   * Result of a status check: includes a hash of the server for which the check
   * was issued, the status, and the list of models on the server (only fetched
   * when the server is connected and compatible)
   */
  struct StatusCheck
  {
    std::string hash;
    dls_model::NetworkStatus status;
    std::map<std::string, dls_model::RemoteModelMetadata> pipelines;
  };

  /**
   * Start local server, if applicable. If the selected server is local, this will start
   * the process to run that server
   */
  void StartLocalServerIfNeeded();

  /**
   * Everything a status check needs to know about the current server. It is
   * captured on the GUI thread by GetStatusCheckRequest(), so that the status
   * check itself never reads model state that the GUI thread may be changing
   */
  struct StatusCheckRequest
  {
    bool        has_server = false;
    std::string hash;
    std::string url;
    bool        tunnel_missing = false;
  };

  /** Capture the request for a status check. Call on the GUI thread. */
  StatusCheckRequest GetStatusCheckRequest();

  /**
   * Perform a status check, including fetching the list of models. Runs on a
   * worker thread; it only uses the request and the REST connection objects.
   */
  StatusCheck AsyncCheckStatus(const StatusCheckRequest &request);

  /** Apply the results of async server authentication to the model */
  void ApplyStatusCheckResponse(const StatusCheck &result);

  /** Progress for server interactions */
  irisRangedPropertyAccessMacro(ServerProgress, double)

  /**
   * Get available models on the server. This does not access the network: the
   * list is fetched by AsyncCheckStatus() and is empty unless connected.
   */
  std::map<std::string, dls_model::RemoteModelMetadata> GetRemotePipelines();

  /**
   * The description of one model on the server, or nullptr if there is no
   * such model or we are not connected. Like GetRemotePipelines(), this does
   * not access the network, and it doesn't copy the list either, so it is
   * cheap enough to call on every mouse event.
   */
  const dls_model::RemoteModelMetadata *FindRemoteModelMetadata(const std::string &id);

  /** Get the ids of the available models, in the order listed by the server */
  std::vector<std::string> GetRemotePipelineIdsInServerOrder();

  /**
   * Read the list of models from the server's reply to v3/models (JSON).
   * Throws an IRISException if the reply is not a list of models.
   */
  static std::map<std::string, dls_model::RemoteModelMetadata> ParseRemotePipelines(const std::string &json);

  /**
   * The model whose information card is shown to the user (in the preferences
   * dialog). All the models of the server are listed, in the server's order
   * and under their names. This is only for looking at the models: which
   * model a tool uses is chosen with the tool, since not every model works
   * with every tool
   */
  using ModelCardDomain = OrderedItemSetDomain<std::string, std::string>;
  irisGenericPropertyAccessMacro(ModelCardId, std::string, ModelCardDomain)

  /** The information card of that model. What the server didn't send is empty */
  irisSimplePropertyAccessMacro(ModelCardVersion, std::string)

  /**
   * The kinds of prompts that model takes and ITK-SNAP can make, as the
   * server names them ("point", "lasso", "scribble"), separated by commas
   */
  irisSimplePropertyAccessMacro(ModelCardPrompts, std::string)
  irisSimplePropertyAccessMacro(ModelCardURL, std::string)
  irisSimplePropertyAccessMacro(ModelCardCitation, std::string)
  irisSimplePropertyAccessMacro(ModelCardLicense, std::string)

  /** Reset all statuses and proxy URL to inital state */
  void ResetConnection();

  /** AbstractDLSBackend: a session with the model and the image to segment.
      The image (or for a 2D model, its slice in the view) is only sent when
      it is not the one the server already has */
  void Prepare(const std::string &model_id, ImageWrapperBase *layer, int view) override;

  /** AbstractDLSBackend: changes with a new session or image, and with each
      of the calls below */
  unsigned long GetStateGeneration() const override { return m_ServerStateGeneration; }

  /** AbstractDLSBackend: run a prompt and return the server's mask */
  DLSMask Interact(const Prompt &prompt) override;

  /** AbstractDLSBackend: start a new, empty object */
  void Reset() override;

  /** AbstractDLSBackend: put the server back to a state (the v3 restore route) */
  void RestoreState(const DLSMask &mask, const std::vector<Prompt> &prompts) override;

  /** Set a delegate for reporting progress */
  irisGetSetMacro(ProgressDelegate, AbstractProgressDelegate *)

protected:
  DeepLearningSegmentationModel();
  virtual ~DeepLearningSegmentationModel();

  std::string m_ActiveSession, m_ActiveSessionModel;


  GlobalUIModel *m_ParentModel;  

  // Property model for server selection
  typedef AbstractPropertyModel<int, ServerDomain> ServerModelType;
  SmartPtr<ServerModelType> m_ServerModel;

  SmartPtr<AbstractSimpleBooleanProperty> m_IsServerConfiguredModel;

  SmartPtr<AbstractSimpleStringProperty> m_ServerDisplayURLModel;

  // Index of the currently selected server or -1 if no server is selected
  int m_ServerIndex = -1;

  // Local port number - local servers run on an ephemeral port
  int m_LocalPortNumber = -1;

  // Whether or not the communication with the server is active.
  SmartPtr<ConcreteSimpleBooleanProperty> m_IsActiveModel;

  // Proxy URL - used when tunneling is enabled
  SmartPtr<ConcreteSimpleStringProperty> m_ProxyURLModel;

  // Status is broken into several parts and used to generate the overall status


  // Server status
  SmartPtr<ConcretePropertyModel<dls_model::NetworkStatus, TrivialDomain>> m_NetworkStatusModel;
  SmartPtr<ConcretePropertyModel<dls_model::TunnelStatus, TrivialDomain>> m_TunnelStatusModel;
  SmartPtr<ConcretePropertyModel<dls_model::LocalServerStatus, TrivialDomain>> m_LocalServerStatusModel;

  typedef AbstractPropertyModel<dls_model::ConnectionStatus, TrivialDomain> ServerStatusModelType;
  SmartPtr<ServerStatusModelType> m_ServerStatusModel;

  bool GetServerStatusValue(dls_model::ConnectionStatus &value);

  // List of models supported by the current server. Only accessed on the GUI
  // thread; filled in from the results of AsyncCheckStatus()
  std::map<std::string, dls_model::RemoteModelMetadata> m_RemoteModelMetadata;

  // Request the list of models from the server (called from AsyncCheckStatus)
  std::map<std::string, dls_model::RemoteModelMetadata> FetchRemotePipelines(RESTClient<DLSServerTraits> &cli);

  // The model whose information card is shown. As with the tools, the choice
  // is kept when the server doesn't have the model, and the first model is
  // shown meanwhile
  std::string m_ModelCardId;
  SmartPtr<AbstractPropertyModel<std::string, ModelCardDomain>> m_ModelCardIdModel;
  bool GetModelCardIdValueAndRange(std::string &value, ModelCardDomain *domain);
  void SetModelCardIdValue(std::string value);

  // The fields of the card, each read from the metadata of that model
  SmartPtr<AbstractSimpleStringProperty> m_ModelCardVersionModel, m_ModelCardURLModel, m_ModelCardPromptsModel;
  SmartPtr<AbstractSimpleStringProperty> m_ModelCardCitationModel, m_ModelCardLicenseModel;
  const dls_model::RemoteModelMetadata *GetModelCardMetadata();
  bool GetModelCardVersionValue(std::string &value);
  bool GetModelCardPromptsValue(std::string &value);
  bool GetModelCardURLValue(std::string &value);
  bool GetModelCardCitationValue(std::string &value);
  bool GetModelCardLicenseValue(std::string &value);

  // Current progress
  SmartPtr<ConcreteRangedDoubleProperty> m_ServerProgressModel;

  // Command used to update progress
  void ProgressCallback(itk::Object *source, const itk::EventObject &event);
  using CommandType = itk::MemberCommand<Self>;
  SmartPtr<CommandType> m_ProgressCommand;

  // List of available servers
  std::vector<SmartPtr<DeepLearningServerPropertiesModel>> m_ServerProperties;

  // REST client definition
  using RESTClientType = RESTClient<DLSServerTraits>;
  using RESTSharedDataType = RESTSharedData<DLSServerTraits>;

  // Data shared between REST sessions, includes cookies, etc.
  RESTSharedDataType *m_RESTSharedData;

  // The current view of the image that is available to the DLS server
  size_t m_RemoteImageViewHash = 0;

  // The slice view of the session's image, which a 2D model's clicks and
  // results are in (see Prepare)
  int m_SessionView = 0;

  bool GetServerValueAndRange(int &value, ServerDomain *domain);
  void SetServerValue(int value);
  bool GetServerIsConfiguredValue(bool &value);
  bool GetServerDisplayURLValue(std::string &value);

  // Changes whenever the server's state for the AI brush's current object
  // changes or may have been lost: a new session, a new image, or a prompt,
  // reset or restore (see AbstractDLSBackend::GetStateGeneration)
  unsigned long m_ServerStateGeneration = 1;

  // Check the reply to a request (rc is what the request returned), and throw
  // an exception with the server's message, after what, if it is an error. If
  // the server ended our session, forget it (the next request starts a new
  // one) and throw SessionLostException
  void CheckReply(RESTClientType &cli, bool rc, const char *what);

  // Forget the session with the server, so that the next Prepare starts a
  // new one and sends the image again
  void ForgetSession();

  // The image region of the active segmentation, whose grid the masks are on
  itk::ImageRegion<3> GetSegmentationRegion();

  // Get the server metadata for a model with a given ID or throw exception if model
  // is not in the metadata list
  const dls_model::RemoteModelMetadata &GetRemoteModelMetadata(const std::string &id);

  std::string GetActualServerURL();

  // A mutex used to prevent multiple overlapping REST calls.
  // TODO: make tunneling more flexible so we don't have to do this
  std::mutex m_Mutex;

  // Local server delegate
  AbstractLocalDeepLearningServerDelegate *m_LocalServerDelegate = nullptr;

  // Delegate for reporting progress
  AbstractProgressDelegate *m_ProgressDelegate = nullptr;

  dls_model::ConnectionStatus MergeStatuses();

};


#endif // DEEPLEARNINGSEGMENTATIONCLIENT_H

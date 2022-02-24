/*
 * Copyright 2022 Max Planck Institute for Software Systems *
 */

#ifndef SRC_HINDSIGHTGRPC_SERVER_H_
#define SRC_HINDSIGHTGRPC_SERVER_H_

#include <grpc/support/log.h>
#include <grpcpp/grpcpp.h>
#include <json.hpp>

#include <iostream>
#include <memory>
#include <string>
#include <thread>
#include <vector>
#include <atomic>
#include <mutex>
#include <map>


extern "C" {
  #include "hindsight.h"
}

#include "helloworld.grpc.pb.h"

using grpc::Server;
using grpc::ServerAsyncResponseWriter;
using grpc::ServerBuilder;
using grpc::ServerCompletionQueue;
using grpc::ServerContext;
using grpc::Status;
using grpc::Channel;
using grpc::ClientAsyncResponseReader;
using grpc::ClientContext;
using grpc::CompletionQueue;
using grpc::Status;
using helloworld::Greeter;
using helloworld::HelloReply;
using helloworld::HelloRequest;
using json = nlohmann::json;

namespace hindsightgrpc {

class ServerHandler;
class ChildClient;

void set_hindsight_status(bool is_enabled);

struct AddressInfo {
  public:
    AddressInfo(std::string name, std::string port, std::string deploy_addr, std::string hostname, std::string agent_port) : hostname(hostname), name(name), deploy_addr(deploy_addr), port(port), agent_port(agent_port) {}
    AddressInfo() {}
    std::string hostname;
    std::string port;
    std::string deploy_addr;
    std::string name;
    std::string agent_port;
    std::string get_connection_address() { return hostname + ":" + port; }
};

/* A potential outgoing call to an api in a different service*/
class Outcall {
  public:
    Outcall(std::string service_name, std::string api_name, double probability) : service_name(service_name), api_name(api_name), probability(probability) {}
    friend std::ostream& operator<<(std::ostream& os, const Outcall& outcall) {
      os << outcall.service_name << "," << outcall.api_name << "," << outcall.probability;
      return os;
    }

    std::string get_unique_name() { return service_name + ":" + api_name; }
    std::string get_service_name() { return service_name; }
    std::string get_api_name() { return api_name; }
    double get_probability() { return probability; }
  private:
    std::string service_name;
    std::string api_name;
    double probability;
};

/* An API provided by the service */
class API {
  public:
    API(std::string name, int exec, std::vector<Outcall> children) : name(name), exec(exec), children(children) {}
    API() {}
    friend std::ostream& operator<<(std::ostream& os, const API& api) {
      os << api.name << ": " << api.exec << "\n";
      for (auto child : api.children) {
        os << "\t\t" << child << "\n";
      }
      return os;  
    }
 
    std::vector<Outcall> children; 
  private:
    std::string name;
    int exec;
};

/* A service config*/
class ServiceConfig {
  public:
    ServiceConfig(std::string name, std::map<std::string, API> apis) : name(name), apis(apis) {}

    friend std::ostream& operator<<(std::ostream& os, const ServiceConfig& config) {
      os << config.name << "\n";
      for (auto api : config.apis) {
        os << "\t" << api.second << "\n";
      }
      return os;
    }

    std::string Name() {return name;}

    API get_api(std::string api_name) { return apis[api_name]; }

    const std::map<std::string, API>& get_apis() { return apis; }

  private:
    std::string name;
    std::map<std::string, API> apis;
};

json parse_config(std::string fname);
ServiceConfig get_service_config(json global_config, std::string service_name);
std::map<std::string, AddressInfo> get_address_map(json global_config);

/* A simple async gRPC server that can run multiple threads. */
class ServerImpl final {
 public:
  ServerImpl(ServiceConfig config, std::map<std::string, AddressInfo> addresses);
  ~ServerImpl();

  /* Runs the specified number of handler threads */
  void Run(int nthreads);

  /* Initiates shutdown of the RPC server and awaits handlers */
  void Shutdown();

  /* Waits for all handlers to complete */
  void Join();

  /* Thread-safe access to RPC clients*/
  ChildClient* GetClient(std::string address);

  std::string get_address(std::string service_name) { return addresses[service_name].get_connection_address(); }

 public:
  Greeter::AsyncService service_;
  std::atomic_bool alive;
  ServiceConfig config;

 private:
  // Clients to other RPC servers
  std::mutex clients_mutex;
  std::map<std::string, ChildClient*> clients;

  std::map<std::string, AddressInfo> addresses;

  // Server multi-threading
  std::vector<std::thread> threads;
  std::vector<ServerHandler*> handlers;

  // gRPC bits
  std::vector<std::unique_ptr<ServerCompletionQueue>> cqs;
  std::unique_ptr<Server> server_;
};

/* A handler thread of the server */
class ServerHandler {
 public:
  ServerHandler(ServerImpl* server, int handlerid, ServerCompletionQueue* cq, std::string local_address, ServiceConfig config) :
    server_(server), handlerid_(handlerid), cq_(cq), request_id_seed(0),
    clients(), local_address(local_address), config(config) {}
  ~ServerHandler() {}

  void Run();
  void PrepareNextRequest();
  ChildClient* GetClient(std::string address);

 private:
  int request_id_seed;
  std::map<std::string, ChildClient*> clients;
  ServiceConfig config;

 public:
  ServerImpl* server_;
  int handlerid_;
  std::string local_address;
  ServerCompletionQueue* cq_;
};

class Request;
class ChildCall;

/* A client to another gRPC server */
class ChildClient {
 public:
  explicit ChildClient(std::string address);
  ~ChildClient();

  ChildCall* Call(Request* parent, Outcall* outcall);

 public:
  std::string address;
  std::shared_ptr<Channel> channel;
  std::unique_ptr<Greeter::Stub> stub;
};

/* gRPC's completion queue uses void* pointers for any events.
We'll assume that all of these void* pointers are instances of this
Callback class.  We'll call the Proceed function */
class Callback {
 public:
  virtual void Proceed() = 0;
  virtual ~Callback(){}
};

// A request to this server
class Request : public Callback {
 public:
  Request(ServerHandler* handler, int requestid);
  ~Request();

  void Proceed();
  void InvokeChildren(std::vector<Outcall> calls);
  void ChildResponseReceived(ChildCall* call);
  void Complete();

 public:
  int id;
  ServerHandler* handler_;
  Greeter::AsyncService* service_;

  // gRPC request and response
  HelloRequest request_;
  HelloReply reply_;

  // gRPC pieces about the request
  ServerContext ctx_;
  ServerAsyncResponseWriter<HelloReply> responder_;

  // Implemented as a state machine similar to the gRPC async example
  enum CallStatus { CREATE, PROCESS, AWAITCHILDREN, FINISH };
  CallStatus status_;

  int outstanding_children;

 private:
  TraceState tracestate;  // Intermediate hindsight trace state
};

// A call to another RPC server
class ChildCall : public Callback {
 public:
  ChildCall(ChildClient* child, Request* parent, Outcall* outcall);
  ~ChildCall();

  // Initiates the call
  void SendCall();

  // The callback invoked by gRPC when a response is received
  void Proceed();

 private:
  // Server pieces
  ChildClient* child_;
  Request* parent_;
  Outcall* outcall_;

  // gRPC pieces
  ClientContext context;
  std::unique_ptr<ClientAsyncResponseReader<HelloReply>> response_reader;

 public:
  // gRPC reply
  Status status;
  HelloReply reply;
};


}  // namespace hindsightgrpc

#endif  // SRC_HINDSIGHTGRPC_SERVER_H_

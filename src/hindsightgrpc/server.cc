/*
 * Copyright 2022 Max Planck Institute for Software Systems *
 */

#include "server.h"

#include <grpc/support/log.h>
#include <grpcpp/grpcpp.h>
#include <json.hpp>

#include <iostream>
#include <fstream>
#include <memory>
#include <string>
#include <thread>
#include <vector>
#include <atomic>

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

// Use to enable or disable hindsight
bool hindsight_enabled = true;
// #define HINDSIGHT(x) {x}
// #define HINDSIGHT(x) if{}
#define HINDSIGHT(x) {if (hindsight_enabled) {x}}

// #define HINDSIGHT_LOG(x) {}
#define HINDSIGHT_LOG(x) HINDSIGHT(hindsight_log(x);)

namespace hindsightgrpc {

void set_hindsight_status(bool is_enabled) {
  hindsight_enabled = is_enabled;
}

json parse_config(std::string filename) {
  std::ifstream fin(filename);
  json j;
  fin >> j;
  return j;
}

ServiceConfig get_service_config(json global_config, std::string service_name) {
  std::map<std::string, API> apis;
  bool found = false;
  for (auto it : global_config["services"]) {
    if (it["name"] == service_name) {
      for (auto ait : it["apis"]) {
        std::vector<Outcall> children;
        for (auto chit : ait["children"]) {
          Outcall child = Outcall(chit["service"], chit["api"], chit["probability"]);
          children.push_back(child);
        }
        API api = API(ait["name"], ait["exec"], children);
        apis[ait["name"]] = api;
      }
      // We have found the service!
      found = true;
      break;
    }
  }
  if (!found) {
    service_name = "";
  }
  return ServiceConfig(service_name, apis);
}

std::map<std::string, AddressInfo> get_address_map(json global_config) {
  std::map<std::string, AddressInfo> addresses;

  for (auto it : global_config["addresses"]) {
    addresses[it["name"]] = AddressInfo(it["name"], it["port"], it["deploy_addr"], it["hostname"], it["agent_port"]);
  }

  return addresses;
}

ServerImpl::ServerImpl(ServiceConfig config, std::map<std::string, AddressInfo> addresses) : alive(true), clients(), config(config), addresses(addresses) {}

ServerImpl::~ServerImpl() {
  Shutdown();
}

void hindsight_log(std::string message) {
  hindsight_tracepoint((char*) message.c_str(), message.length()+1);
}

void ServerImpl::Run(int nhandlers) {
  AddressInfo info = addresses[config.Name()];

  HINDSIGHT(
    HindsightConfig cfg = hindsight_load_config(config.Name().c_str());
    // Manually override the cfg.address for breadcrumbs
    std::string breadcrumb = info.hostname + ":" + info.agent_port;

    cfg.address = (char*) malloc(sizeof(char) * (breadcrumb.size() + 1));
    breadcrumb.copy(cfg.address, breadcrumb.size());
    cfg.address[breadcrumb.size()] = '\0';

    hindsight_init_with_config(config.Name().c_str(), cfg);
  )

  std::string server_address(info.deploy_addr + ":" + info.port);

  // Build the gRPC server
  ServerBuilder builder;
  builder.AddListeningPort(server_address, grpc::InsecureServerCredentials());
  builder.RegisterService(&service_);
  for (int i = 0; i < nhandlers; i++) {
    cqs.push_back(builder.AddCompletionQueue());
  }
  server_ = builder.BuildAndStart();
  std::cout << "Server listening on " << server_address << std::endl;
  std::cout << "Server config " << config << std::endl;

  std::string local_address = "";
  HINDSIGHT(
    local_address = std::string(hindsight_get_local_address());
    std::cout << "Using " << local_address << " for Hindsight breadcrumb" << std::endl;
  )

  // Start the handler threads
  std::cout << "Starting " << nhandlers << " handlers" << std::endl;
  for (int i = 0; i < nhandlers; i++) {
    ServerHandler* handler = new ServerHandler(this, i, cqs[i].get(), local_address, config);
    handlers.push_back(handler);
    threads.push_back(std::thread(&ServerHandler::Run, handler));
  }
}

void ServerImpl::Shutdown() {
  server_->Shutdown();
  alive = false;
  // Always shutdown the completion queue after the server.
  Join();
}

void ServerImpl::Join() {
  for (int i = 0; i < threads.size(); i++) {
    threads[i].join();
  }
}

ChildClient* ServerImpl::GetClient(std::string address) {
  std::lock_guard<std::mutex> guard(clients_mutex);
  auto it = clients.find(address);
  if (it != clients.end()) {
    return it->second;
  }
  ChildClient* client = new ChildClient(address);
  clients[address] = client;
  return client;
}

void ServerHandler::Run() {
  // Spawn a new CallData instance to serve new clients.
  new Request(this, 0);
  void* tag;  // uniquely identifies a request.
  bool ok;
  while (server_->alive) {
    // Block waiting to read the next event from the completion queue. The
    // event is uniquely identified by its tag, which in this case is the
    // memory address of a CallData instance.
    // The return value of Next should always be checked. This return value
    // tells us whether there is any kind of event or cq_ is shutting down.
    GPR_ASSERT(cq_->Next(&tag, &ok));
    GPR_ASSERT(ok);
    reinterpret_cast<Callback*>(tag)->Proceed();
    // static_cast<Callback*>(tag)->Proceed();
  }
  cq_->Shutdown();
}

void ServerHandler::PrepareNextRequest() {
  // The completion queue stuff happens within the request class
  new Request(this, request_id_seed++);
}

// Assumed not to be thread safe
ChildClient* ServerHandler::GetClient(std::string address) {
  auto it = clients.find(address);
  if (it != clients.end()) {
    return it->second;
  }
  ChildClient* client = server_->GetClient(address);
  clients[address] = client;
  return client;
}


Request::Request(ServerHandler* handler, int requestid) : handler_(handler),
    id(requestid), service_(&handler->server_->service_), responder_(&ctx_),
    status_(CREATE), outstanding_children(0) {
  // Invoke the serving logic right away.
  Proceed();
}

Request::~Request() {}

void Request::Proceed() {
  if (status_ == CREATE) {
    status_ = PROCESS;
    service_->RequestSayHello(&ctx_, &request_, &responder_, handler_->cq_,
      handler_->cq_, this);

  } else if (status_ == PROCESS) {
    /* This is the point where an RPC request has just been received */
    HINDSIGHT(  // The HINDSIGHT macro can be done better than this
      if (request_.has_hindsight()) {
        auto hindsight_context = request_.hindsight();

        // First set the trace ID
        hindsight_begin(hindsight_context.trace_id());

        // Then add the provided breadcrumbs
        for (int i = 0; i < hindsight_context.breadcrumb_size(); i++) {
          std::string breadcrumb = hindsight_context.breadcrumb(i);
          hindsight_breadcrumb(breadcrumb.c_str());
        }
      } else {
        std::cout << "no hindsight!" << std::endl;
        hindsight_end();
      }

      HINDSIGHT_LOG("Received new request");
    )

    API api_info = handler_->server_->config.get_api(request_.name());
    // TODO: Process something for mid-point of the execution value (api_info.exec) of this API!
    float* values = new float[10000];

    float x = 5.0;
    for (int i = 0; i < 100000; i++) {
      values[i * 9999 % 10000] = (x *= 1.156);
    }

    delete values;

    handler_->PrepareNextRequest();

    // Use the child-call services based on the API info in the ServiceConfig
    std::vector<Outcall> child_calls;
    for (auto child : api_info.children) {
      int probability = int(child.get_probability() * 100);
      if (rand() % 100 < probability) {
        std::string log_stmt = "Making child call to " + child.get_unique_name();
        HINDSIGHT_LOG(log_stmt.c_str());
        child_calls.push_back(child);
      } else {
        std::string log_stmt = "Not making child call to " + child.get_unique_name();
        HINDSIGHT_LOG(log_stmt.c_str());
      }
    }
    if (child_calls.size() > 0) {
      InvokeChildren(child_calls);
    } else {
      Complete();
    }

    // Request still in progress, save its trace state
    HINDSIGHT(
      tracestate = hindsight_detach();
    )
  } else if (status_ == FINISH) {
    HINDSIGHT(
      hindsight_attach(&tracestate);
    )

    HINDSIGHT_LOG("Rpc response send complete");

    GPR_ASSERT(status_ == FINISH);


    HINDSIGHT_LOG("Request complete");
    HINDSIGHT(
      hindsight_end();
    )

    // Once in the FINISH state, deallocate ourselves (CallData).
    delete this;

  } else {
    std::cout << "Unexpected transition" << std::endl;
  }
}

void Request::InvokeChildren(std::vector<Outcall> outcalls) {
  status_ = AWAITCHILDREN;

  for (auto outcall : outcalls) {
    std::string address = handler_->server_->get_address(outcall.get_service_name());
    ChildClient* client = handler_->GetClient(address);
    outstanding_children++;
    client->Call(this, &outcall);
  }

  HINDSIGHT_LOG("Awaiting child responses");
}

void Request::ChildResponseReceived(ChildCall* call) {
  HINDSIGHT(
    hindsight_attach(&tracestate);
  )

  HINDSIGHT_LOG("Child response received");

  if (call->status.ok()) {
    HINDSIGHT_LOG("Received");
    HINDSIGHT_LOG(call->reply.message());
  } else {
    HINDSIGHT_LOG("RPC failed");
  }
  delete call;

  outstanding_children--;
  if (outstanding_children == 0) {
    Complete();
  } else {
    HINDSIGHT_LOG("Awaiting remaining child responses");
  }

  HINDSIGHT(
    tracestate = hindsight_detach();
  )
}

void Request::Complete() {
  HINDSIGHT_LOG("Constructing rpc response");

  // The actual processing.
  std::string prefix("Hello ");
  reply_.set_message(prefix + request_.name());

  HINDSIGHT(
    reply_.mutable_hindsight()->set_trace_id(hindsight_get_traceid());
    reply_.mutable_hindsight()->add_breadcrumb(handler_->local_address);
  )

  // And we are done! Let the gRPC runtime know we've finished, using the
  // memory address of this instance as the uniquely identifying tag for
  // the event.
  status_ = FINISH;
  responder_.Finish(reply_, Status::OK, this);

  HINDSIGHT_LOG("Sending rpc response");
}

ChildClient::ChildClient(std::string address) : address(address),
  channel(grpc::CreateChannel(address, grpc::InsecureChannelCredentials())),
  stub(Greeter::NewStub(channel)) {}

ChildClient::~ChildClient() {}

ChildCall* ChildClient::Call(Request* parent, Outcall* outcall) {
  //TODO: Modify this to accept an Outcall parameter
  ChildCall* call = new ChildCall(this, parent, outcall);
  call->SendCall();
  return call;
}

ChildCall::ChildCall(ChildClient* child, Request* parent, Outcall* outcall) : child_(child),
  parent_(parent), outcall_(outcall) {}

ChildCall::~ChildCall() {}

void ChildCall::SendCall() {
  HINDSIGHT_LOG("Sending child rpc call");

  // Create the RPC request
  HelloRequest request;
  request.set_name(outcall_->get_api_name());
  HINDSIGHT(
    request.mutable_hindsight()->set_trace_id(hindsight_get_traceid());
    request.mutable_hindsight()->add_breadcrumb(
        parent_->handler_->local_address);
  )

  // Start the call using the parent request's completion queue
  response_reader = child_->stub->PrepareAsyncSayHello(&context, request,
    parent_->handler_->cq_);
  response_reader->StartCall();

  // Register this object's Proceed method as the callback upon completion
  response_reader->Finish(&reply, &status, this);
}

// The callback invoked by gRPC when a response is received
void ChildCall::Proceed()  {
  parent_->ChildResponseReceived(this);
}

}  // namespace hindsightgrpc
